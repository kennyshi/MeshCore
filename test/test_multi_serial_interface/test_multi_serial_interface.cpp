#include <gtest/gtest.h>
#include <vector>
#include <deque>
#include <cstring>
#include "helpers/ArduinoSerialInterface.h"
#include "helpers/MultiSerialInterface.h"

namespace {

class MockStream : public Stream {
public:
  std::deque<uint8_t> rx;
  std::vector<uint8_t> tx;

  void pushFrame(const std::vector<uint8_t>& payload) {
    rx.push_back('<');
    rx.push_back(static_cast<uint8_t>(payload.size() & 0xFF));
    rx.push_back(static_cast<uint8_t>((payload.size() >> 8) & 0xFF));
    for (uint8_t b : payload) rx.push_back(b);
  }

  int available() override { return static_cast<int>(rx.size()); }
  int read() override {
    if (rx.empty()) return -1;
    uint8_t b = rx.front();
    rx.pop_front();
    return b;
  }
  size_t write(uint8_t b) override {
    tx.push_back(b);
    return 1;
  }
  size_t write(const uint8_t* buf, size_t size) override {
    tx.insert(tx.end(), buf, buf + size);
    return size;
  }
};

class MockSerialInterface : public BaseSerialInterface {
public:
  bool enabled = false;
  bool connected = false;
  bool write_busy = false;
  int loop_calls = 0;
  std::deque<std::vector<uint8_t>> rx_frames;
  std::vector<std::vector<uint8_t>> tx_frames;

  void enable() override { enabled = true; }
  void disable() override { enabled = false; }
  bool isEnabled() const override { return enabled; }
  bool isConnected() const override { return enabled && connected; }
  void loop() override { loop_calls++; }
  bool isWriteBusy() const override { return write_busy; }

  size_t writeFrame(const uint8_t src[], size_t len) override {
    if (!isConnected() || len == 0) return 0;
    tx_frames.emplace_back(src, src + len);
    return len;
  }

  size_t checkRecvFrame(uint8_t dest[]) override {
    if (!enabled || rx_frames.empty()) return 0;
    auto frame = rx_frames.front();
    rx_frames.pop_front();
    memcpy(dest, frame.data(), frame.size());
    return frame.size();
  }
};

bool g_mock_port_open = false;
bool mockPortOpen() { return g_mock_port_open; }

}  // namespace

TEST(ArduinoSerialInterfaceTest, LegacyModeIsAlwaysConnectedWhenEnabled) {
  MockStream stream;
  ArduinoSerialInterface usb;
  usb.begin(stream);  // default always_connected = true
  EXPECT_FALSE(usb.isConnected());

  usb.enable();
  EXPECT_TRUE(usb.isConnected());

  uint8_t payload[] = {0x00};
  EXPECT_EQ(1u, usb.writeFrame(payload, 1));
  ASSERT_EQ(4u, stream.tx.size());
  EXPECT_EQ('>', stream.tx[0]);
  EXPECT_EQ(1u, stream.tx[1]);
  EXPECT_EQ(0u, stream.tx[2]);
  EXPECT_EQ(0x00u, stream.tx[3]);
}

TEST(ArduinoSerialInterfaceTest, CoexistenceModeWaitsForFirstFrameAndDetectsCdcClose) {
  MockStream stream;
  ArduinoSerialInterface usb;
  g_mock_port_open = false;
  usb.begin(stream, false, mockPortOpen);
  usb.enable();

  // Idle USB should not claim connected or write unsolicited frames
  EXPECT_FALSE(usb.isConnected());
  uint8_t push[] = {0x83};
  EXPECT_EQ(0u, usb.writeFrame(push, 1));
  EXPECT_TRUE(stream.tx.empty());

  // Host opens port (DTR high) but has not sent a companion frame yet
  g_mock_port_open = true;
  usb.loop();
  EXPECT_FALSE(usb.isConnected());

  // Host sends a valid companion frame -> USB becomes connected
  stream.pushFrame({0x16, 0x03});
  uint8_t dest[MAX_FRAME_SIZE];
  EXPECT_EQ(2u, usb.checkRecvFrame(dest));
  EXPECT_EQ(0x16u, dest[0]);
  EXPECT_EQ(0x03u, dest[1]);
  EXPECT_TRUE(usb.isConnected());

  // Replies now transmit over USB
  uint8_t reply[] = {0x0D, 0x0E};
  EXPECT_EQ(2u, usb.writeFrame(reply, 2));
  EXPECT_EQ(5u, stream.tx.size());

  // Falling edge on USB CDC port (host closes port / cable unplugged) disconnects cleanly
  g_mock_port_open = false;
  usb.loop();
  EXPECT_FALSE(usb.isConnected());
  EXPECT_EQ(0u, usb.writeFrame(push, 1));
}

TEST(ArduinoSerialInterfaceTest, NonDtrHostStillWorksWhenFrameArrives) {
  MockStream stream;
  ArduinoSerialInterface usb;
  g_mock_port_open = false;  // Host never asserts DTR
  usb.begin(stream, false, mockPortOpen);
  usb.enable();

  stream.pushFrame({0x05});
  uint8_t dest[MAX_FRAME_SIZE];
  EXPECT_EQ(1u, usb.checkRecvFrame(dest));
  EXPECT_TRUE(usb.isConnected());

  // Subsequent loop() with DTR still false must not drop the active session
  usb.loop();
  EXPECT_TRUE(usb.isConnected());
}

TEST(MultiSerialInterfaceTest, RoutesResponsesToRequesterAndBroadcastsPushes) {
  MultiSerialInterface mgr;
  MockSerialInterface ble, wifi, usb;
  ble.connected = true;
  wifi.connected = true;
  usb.connected = false;  // idle

  ASSERT_TRUE(mgr.addInterface(InterfaceType::Bluetooth, &ble));
  ASSERT_TRUE(mgr.addInterface(InterfaceType::WiFi, &wifi));
  ASSERT_TRUE(mgr.addInterface(InterfaceType::USB, &usb));
  mgr.enable();

  // Command arrives from WiFi -> response (< 0x80) goes ONLY to WiFi
  wifi.rx_frames.push_back({0x05});
  uint8_t dest[MAX_FRAME_SIZE];
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  uint8_t resp[] = {0x09, 0x11, 0x22, 0x33, 0x44};
  EXPECT_EQ(sizeof(resp), mgr.writeFrame(resp, sizeof(resp)));
  EXPECT_EQ(1u, wifi.tx_frames.size());
  EXPECT_TRUE(ble.tx_frames.empty());
  EXPECT_TRUE(usb.tx_frames.empty());

  // Push frame (>= 0x80) broadcasts to all connected interfaces (BLE & WiFi), skipping idle USB
  uint8_t push[] = {0x83};
  EXPECT_EQ(1u, mgr.writeFrame(push, 1));
  EXPECT_EQ(1u, ble.tx_frames.size());
  EXPECT_EQ(2u, wifi.tx_frames.size());
  EXPECT_TRUE(usb.tx_frames.empty());

  // Once USB connects and sends a command, replies route only to USB
  usb.connected = true;
  usb.rx_frames.push_back({0x16, 0x03});
  EXPECT_EQ(2u, mgr.checkRecvFrame(dest));
  uint8_t ok[] = {0x00};
  EXPECT_EQ(1u, mgr.writeFrame(ok, 1));
  EXPECT_EQ(1u, usb.tx_frames.size());
  EXPECT_EQ(1u, ble.tx_frames.size());
  EXPECT_EQ(2u, wifi.tx_frames.size());
}

TEST(MultiSerialInterfaceTest, ContactsStreamAndWriteBusyStayBoundToRequester) {
  MultiSerialInterface mgr;
  MockSerialInterface ble, usb;
  ble.connected = true;
  ble.write_busy = true;
  usb.connected = true;
  usb.write_busy = false;

  ASSERT_TRUE(mgr.addInterface(InterfaceType::Bluetooth, &ble));
  ASSERT_TRUE(mgr.addInterface(InterfaceType::USB, &usb));
  mgr.enable();

  uint8_t dest[MAX_FRAME_SIZE];

  // USB initiates CMD_GET_CONTACTS
  usb.rx_frames.push_back({0x04});
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  uint8_t start[] = {2, 1, 0, 0, 0};  // RESP_CODE_CONTACTS_START
  EXPECT_EQ(sizeof(start), mgr.writeFrame(start, sizeof(start)));

  // BLE is busy, but USB is the active contacts requester -> isWriteBusy() must be false!
  EXPECT_FALSE(mgr.isWriteBusy());

  // Interleaved command from BLE mid-sync
  ble.rx_frames.push_back({0x05});
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  uint8_t time_resp[] = {9, 0, 0, 0, 0};  // RESP_CODE_CURR_TIME
  EXPECT_EQ(sizeof(time_resp), mgr.writeFrame(time_resp, sizeof(time_resp)));
  EXPECT_EQ(1u, ble.tx_frames.size());
  EXPECT_EQ(1u, usb.tx_frames.size());

  // Continuing contacts stream must STILL go to USB, not BLE
  uint8_t contact[] = {3, 0xAA};          // RESP_CODE_CONTACT
  uint8_t end_contacts[] = {4, 0, 0, 0, 0};  // RESP_CODE_END_OF_CONTACTS
  EXPECT_EQ(sizeof(contact), mgr.writeFrame(contact, sizeof(contact)));
  EXPECT_EQ(sizeof(end_contacts), mgr.writeFrame(end_contacts, sizeof(end_contacts)));
  EXPECT_EQ(3u, usb.tx_frames.size());
  EXPECT_EQ(1u, ble.tx_frames.size());
}

TEST(MultiSerialInterfaceTest, RoundRobinPollingPreventsStarvation) {
  MultiSerialInterface mgr;
  MockSerialInterface ble, wifi, usb;
  ble.connected = wifi.connected = usb.connected = true;

  ASSERT_TRUE(mgr.addInterface(InterfaceType::Bluetooth, &ble));
  ASSERT_TRUE(mgr.addInterface(InterfaceType::WiFi, &wifi));
  ASSERT_TRUE(mgr.addInterface(InterfaceType::USB, &usb));
  mgr.enable();

  ble.rx_frames.push_back({0x11});
  ble.rx_frames.push_back({0x12});
  wifi.rx_frames.push_back({0x21});
  usb.rx_frames.push_back({0x31});

  uint8_t dest[MAX_FRAME_SIZE];
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  EXPECT_EQ(0x11u, dest[0]);
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  EXPECT_EQ(0x21u, dest[0]);
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  EXPECT_EQ(0x31u, dest[0]);
  EXPECT_EQ(1u, mgr.checkRecvFrame(dest));
  EXPECT_EQ(0x12u, dest[0]);
}

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
