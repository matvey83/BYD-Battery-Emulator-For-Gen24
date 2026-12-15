#ifndef AP_WINDOW_H
#define AP_WINDOW_H

// Whether the access point is switched off once its 5-minute window has passed.
// Always with the factory-default password. With a custom password only when the
// user opted in (APAUTOOFF) and the Wi-Fi network is connected, so the AP is never
// switched off while it is the only way to reach the device.
inline bool ap_window_applies(bool password_is_default, bool auto_off, bool sta_connected) {
  return password_is_default || (auto_off && sta_connected);
}

// Whether the AP may come back while the Wi-Fi network cannot be reached. An AP that
// timed out on the default password stays off; one switched off by the opt-in
// setting comes back, so a lost network does not lock the user out.
inline bool ap_may_restart(bool window_expired, bool password_is_default) {
  return !window_expired || !password_is_default;
}

#endif
