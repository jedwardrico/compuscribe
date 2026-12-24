#pragma once

#include <WiFi.h>

// Radio settings for every Wi-Fi join (cloud backup, time sync). Call right after
// WiFi.mode(WIFI_STA) and before WiFi.begin().
//
// Some ESP32-S3 boards lose packets at full transmit power (weak supply or detuned
// antenna: the router keeps resending, "CCMP replay" in the log), so uploads time out.
// Lowering the power fixed it on a FeatherS3. Raise it (WIFI_POWER_15dBm worked too, with occasional
// retries) if the board is far from the router.
inline void wifiRadioSetup() {
  WiFi.setSleep(false);  // power-save adds latency and drops on a marginal link; transfers are short
  WiFi.setTxPower(WIFI_POWER_8_5dBm);
}
