#include <WiFi.h>
#include <HTTPClient.h>

// Replace with your own credentials and Web App URL
const char* SSID       = "POS JAGA";
const char* PASSWORD   = "135865...";
const char* SCRIPT_URL = "https://script.google.com/macros/.....";

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("Connecting to Wi-Fi: " + String(SSID));
  WiFi.begin(SSID, PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWi-Fi connected!");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());

  Serial.println("\nTesting connection to Google Apps Script...");
  HTTPClient http;
  http.begin(SCRIPT_URL);
  // Apps Script responds with a redirect, so it must be followed
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

  int httpCode = http.GET();
  Serial.print("HTTP status code: ");
  Serial.println(httpCode);

  if (httpCode > 0) {
    Serial.println("Server response:");
    Serial.println(http.getString());
  } else {
    Serial.print("Connection failed: ");
    Serial.println(http.errorToString(httpCode));
  }

  Serial.println("Test finished.");
  http.end();
}

void loop() {}  // The test runs only once