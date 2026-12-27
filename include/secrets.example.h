#pragma once
// Example: copy this file to secrets.h (same folder) and fill in your own networks there.

struct WifiNetwork {
  const char *ssid;
  const char *password;
};

// The board connects to the strongest of these networks
const WifiNetwork WifiNetworks[] = {
  {"network name", "password"},
  {"second network", "password"},
};
