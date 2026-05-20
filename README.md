# WiFi Serial (ESP32)

PlatformIO project for an ESP32 that creates a bidirectional UART-to-Telnet bridge.

- Connects any serial device (3D printer, CNC, MCU) to a Telnet server on port 23
- Forwards all data between Telnet client and hardware UART (Serial2, pins 16/17)
- Boot-intercept: spams CR for 3 seconds on first UART byte to interrupt bootloaders
- Trigger system: auto-send a command when a specific string appears in UART output
- Hex sending, baud-rate switching, escape command system

## Secrets

WiFi credentials are stored in `include/secrets.h` (gitignored).
Copy the template below and fill in your values:

```cpp
#ifndef SECRETS_H
#define SECRETS_H

const char* WIFI_SSID     = "your-ssid";
const char* WIFI_PASSWORD = "your-password";

#endif
```

## Escape Commands

Available via Telnet (prefix with `~`):

| Command | Description |
|---------|-------------|
| `~?` | Help |
| `~arm` / `~disarm` | Boot intercept |
| `~t1 STR CMD` | Set trigger 1 |
| `~t2 STR CMD` | Set trigger 2 |
| `~tc` | Clear triggers |
| `~hex XX...` | Send raw hex bytes |
| `~br RATE` | Change baud rate |
| `~info` | Show status |
