#include <Arduino.h>
#include <WiFi.h>
#include <WiFiServer.h>

#include "secrets.h"

// ─── CONFIG ────────────────────────────────────────────────────────────────
const int   UART_RX_PIN   = 16;
const int   UART_TX_PIN   = 17;
const long  BAUD_RATE     = 115200;
const int   TELNET_PORT   = 23;
// ───────────────────────────────────────────────────────────────────────────

WiFiServer telnetServer(TELNET_PORT);
WiFiClient telnetClient;

// Telnet protocol bytes
const uint8_t TEL_IAC  = 255;
const uint8_t TEL_WILL = 251;
const uint8_t TEL_WONT = 252;
const uint8_t TEL_DO   = 253;
const uint8_t TEL_DONT = 254;
const uint8_t TEL_SGA  = 3;   // Suppress Go Ahead
const uint8_t TEL_ECHO = 1;

// Boot intercept
bool      bootInterceptArmed = false;
bool      bootInterceptActive = false;
unsigned long bootInterceptStart = 0;
const int BOOT_INTERCEPT_DURATION_MS = 3000;
const int BOOT_INTERCEPT_INTERVAL_MS = 50;
unsigned long lastInterceptSend = 0;

// Triggers
String    triggerString = "";
String    triggerCommand = "";
bool      triggerArmed = false;
bool      triggerFired = false;
String    recentChars = "";

String    trigger2String = "";
String    trigger2Command = "";
bool      trigger2Armed = false;
bool      trigger2Fired = false;

void sendUartCommand(String cmd) {
  if (cmd.startsWith("hex:")) {
    String hex = cmd.substring(4);
    for (unsigned int i = 0; i + 1 < hex.length(); i += 2) {
      uint8_t b = (uint8_t)strtol(hex.substring(i, i + 2).c_str(), NULL, 16);
      Serial2.write(b);
    }
  } else {
    Serial2.print(cmd);
    Serial2.print("\r");
  }
}

void telnetSend(const char* msg) {
  if (telnetClient && telnetClient.connected()) {
    telnetClient.print(msg);
  }
  Serial.print(msg);
}

void telnetSend(char c) {
  if (telnetClient && telnetClient.connected()) {
    telnetClient.write(c);
  }
  Serial.write(c);
}

// Negotiate telnet into character mode (no local echo, no line buffering)
void telnetNegotiate() {
  uint8_t negotiate[] = {
    TEL_IAC, TEL_WILL, TEL_SGA,   // We will suppress go-ahead
    TEL_IAC, TEL_WILL, TEL_ECHO,  // We will echo
    TEL_IAC, TEL_DONT, TEL_ECHO,  // Don't you echo
  };
  telnetClient.write(negotiate, sizeof(negotiate));
}

// Process telnet commands (~ prefix)
void processEscapeCommand(String &cmd) {
  cmd.trim();
  if (cmd == "~help" || cmd == "~?") {
    telnetSend("\r\n--- ESP32 UART Bridge Commands ---\r\n");
    telnetSend("~arm         Arm boot intercept (CR spam)\r\n");
    telnetSend("~disarm      Disarm boot intercept\r\n");
    telnetSend("~t1 STR CMD  Set trigger 1\r\n");
    telnetSend("~t2 STR CMD  Set trigger 2\r\n");
    telnetSend("~tc          Clear all triggers\r\n");
    telnetSend("~hex XX..    Send raw hex bytes\r\n");
    telnetSend("~br RATE     Change baud rate\r\n");
    telnetSend("~info        Show status\r\n");
    telnetSend("~?           This help\r\n");
    telnetSend("Ctrl+C sends 0x03 to UART\r\n");
    telnetSend("-------------------------------\r\n");
  } else if (cmd == "~arm") {
    bootInterceptArmed = true;
    bootInterceptActive = false;
    triggerFired = false;
    trigger2Fired = false;
    telnetSend("\r\n[BOOT INTERCEPT ARMED]\r\n");
  } else if (cmd == "~disarm") {
    bootInterceptArmed = false;
    bootInterceptActive = false;
    telnetSend("\r\n[BOOT INTERCEPT DISARMED]\r\n");
  } else if (cmd.startsWith("~t1 ") || cmd.startsWith("~t2 ")) {
    int num = cmd.charAt(2) - '0';
    String rest = cmd.substring(4);
    int sp = rest.indexOf(' ');
    if (sp > 0) {
      String str = rest.substring(0, sp);
      String tcmd = rest.substring(sp + 1);
      if (num == 2) {
        trigger2String = str; trigger2Command = tcmd;
        trigger2Armed = true; trigger2Fired = false;
      } else {
        triggerString = str; triggerCommand = tcmd;
        triggerArmed = true; triggerFired = false;
      }
      recentChars = "";
      String msg = "\r\n[TRIGGER " + String(num) + ": on \"" + str + "\" send \"" + tcmd + "\"]\r\n";
      telnetSend(msg.c_str());
    } else {
      telnetSend("\r\nUsage: ~t1 MATCHSTRING COMMAND\r\n");
    }
  } else if (cmd == "~tc") {
    triggerArmed = false; trigger2Armed = false;
    telnetSend("\r\n[TRIGGERS CLEARED]\r\n");
  } else if (cmd.startsWith("~hex ")) {
    String hex = cmd.substring(5);
    hex.replace(" ", "");
    for (unsigned int i = 0; i + 1 < hex.length(); i += 2) {
      uint8_t b = (uint8_t)strtol(hex.substring(i, i + 2).c_str(), NULL, 16);
      Serial2.write(b);
    }
    telnetSend("\r\n[HEX SENT]\r\n");
  } else if (cmd.startsWith("~br ")) {
    long newBaud = cmd.substring(4).toInt();
    if (newBaud > 0) {
      Serial2.end();
      Serial2.begin(newBaud, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);
      String msg = "\r\n[BAUD: " + String(newBaud) + "]\r\n";
      telnetSend(msg.c_str());
    }
  } else if (cmd == "~info") {
    String msg = "\r\n--- Status ---\r\n";
    msg += "Baud: " + String(BAUD_RATE) + "\r\n";
    msg += "Intercept: " + String(bootInterceptArmed ? "ARMED" : "off") + "\r\n";
    msg += "T1: " + String(triggerArmed ? triggerString + " -> " + triggerCommand : "off") + "\r\n";
    msg += "T2: " + String(trigger2Armed ? trigger2String + " -> " + trigger2Command : "off") + "\r\n";
    msg += "--------------\r\n";
    telnetSend(msg.c_str());
  } else {
    telnetSend("\r\n[Unknown command. Type ~? for help]\r\n");
  }
}

// ─── SETUP ─────────────────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);
  Serial2.begin(BAUD_RATE, SERIAL_8N1, UART_RX_PIN, UART_TX_PIN);

  Serial.print("Connecting to WiFi");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
  }
  Serial.println("\nConnected! IP: " + WiFi.localIP().toString());

  telnetServer.begin();
  telnetServer.setNoDelay(true);
  Serial.println("Telnet server on port 23. Connect with: telnet " + WiFi.localIP().toString());
}

// ─── LOOP ──────────────────────────────────────────────────────────────────
void loop() {
  // Accept new telnet connections
  if (telnetServer.hasClient()) {
    if (telnetClient && telnetClient.connected()) {
      telnetClient.stop();  // drop old connection
    }
    telnetClient = telnetServer.accept();
    telnetClient.setNoDelay(true);
    telnetNegotiate();
    telnetSend("\r\n=== ESP32 UART Bridge ===\r\n");
    telnetSend("Type ~? for escape commands\r\n");
    telnetSend("Everything else goes straight to UART\r\n\r\n");
  }

  // Telnet → UART (character at a time for real-time feel)
  static String lineBuffer = "";
  static bool inEscape = false;
  static uint8_t iacState = 0;  // telnet IAC negotiation state

  if (telnetClient && telnetClient.connected()) {
    while (telnetClient.available()) {
      uint8_t b = telnetClient.read();

      // Handle telnet IAC sequences (skip them)
      if (iacState == 1) {
        // Got IAC + command byte, expect option byte
        if (b == TEL_WILL || b == TEL_WONT || b == TEL_DO || b == TEL_DONT) {
          iacState = 2;
          continue;
        }
        iacState = 0;
        continue;
      }
      if (iacState == 2) {
        // Option byte — sequence complete
        iacState = 0;
        continue;
      }
      if (b == TEL_IAC) {
        iacState = 1;
        continue;
      }

      // Check for ~ escape at start of line
      if (b == '~' && lineBuffer.length() == 0) {
        inEscape = true;
        lineBuffer = "~";
        continue;
      }

      if (inEscape) {
        if (b == '\r' || b == '\n') {
          processEscapeCommand(lineBuffer);
          lineBuffer = "";
          inEscape = false;
        } else if (b == 0x7f || b == 0x08) {
          if (lineBuffer.length() > 1) lineBuffer.remove(lineBuffer.length() - 1);
        } else {
          lineBuffer += (char)b;
        }
        continue;
      }

      // Normal data — send straight to UART
      Serial2.write(b);
      lineBuffer = "";  // reset line tracking on any non-newline
      if (b == '\r' || b == '\n') lineBuffer = "";
    }
  }

  // UART → Telnet + USB Serial (batched for performance)
  {
    uint8_t buf[256];
    size_t n = 0;
    while (Serial2.available() && n < sizeof(buf)) {
      buf[n++] = Serial2.read();
    }
    if (n > 0) {
      // Send batch to telnet + USB serial
      if (telnetClient && telnetClient.connected()) {
        telnetClient.write(buf, n);
      }
      Serial.write(buf, n);

      // Boot intercept: first byte triggers CR spam
      if (bootInterceptArmed && !bootInterceptActive) {
        bootInterceptActive = true;
        bootInterceptStart = millis();
        lastInterceptSend = 0;
        telnetSend("\r\n[BOOT DETECTED — spamming CR for 3s...]\r\n");
      }

      // Trigger matching
      for (size_t i = 0; i < n; i++) {
        recentChars += (char)buf[i];
      }
      if (recentChars.length() > 200) {
        recentChars = recentChars.substring(recentChars.length() - 200);
      }
      if (triggerArmed && !triggerFired) {
        if (recentChars.indexOf(triggerString) >= 0) {
          triggerFired = true;
          telnetSend("\r\n[TRIGGER 1 FIRED]\r\n");
          sendUartCommand(triggerCommand);
          recentChars = "";
        }
      }
      if (trigger2Armed && !trigger2Fired) {
        if (recentChars.indexOf(trigger2String) >= 0) {
          trigger2Fired = true;
          telnetSend("\r\n[TRIGGER 2 FIRED]\r\n");
          sendUartCommand(trigger2Command);
        }
      }
    }
  }

  // Boot intercept: spam CR while active
  if (bootInterceptActive) {
    unsigned long now = millis();
    if (now - bootInterceptStart < BOOT_INTERCEPT_DURATION_MS) {
      if (now - lastInterceptSend >= BOOT_INTERCEPT_INTERVAL_MS) {
        Serial2.write('\r');
        lastInterceptSend = now;
      }
    } else {
      bootInterceptActive = false;
      bootInterceptArmed = false;
      telnetSend("\r\n[BOOT INTERCEPT DONE]\r\n");
    }
  }

  // Also forward USB Serial → UART (for direct USB use)
  while (Serial.available()) {
    Serial2.write(Serial.read());
  }
}
