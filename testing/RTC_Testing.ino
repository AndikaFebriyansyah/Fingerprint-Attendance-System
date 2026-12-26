// Date and time functions using a DS3231 RTC connected via I2C and Wire lib
#include "RTClib.h"

RTC_DS3231 rtc;

int tahun;
byte bulan, hari, jam, menit, detik;
char daysOfTheWeek[7][12] = { "Minggu", "Senin", "Selasa", "Rabu", "Kamis", "Jumat", "Sabtu" };

void setup() {
  Serial.begin(9600);

  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    Serial.flush();
    while (1) delay(10);
  }

  if (rtc.lostPower()) {
    Serial.println("RTC lost power, let's set the time!");

    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }
}

void loop() {
  DateTime now = rtc.now() + TimeSpan(0, 0, 0, 39);
  tahun = now.year();
  bulan = now.month();
  hari  = now.day();
  jam   = now.hour();
  menit = now.minute();
  detik = now.second();

  Serial.print(tahun);
  Serial.print('/');
  Serial.print(bulan);
  Serial.print('/');
  Serial.print(hari);
  Serial.print(" (");
  Serial.print(daysOfTheWeek[now.dayOfTheWeek()]);
  Serial.print(") ");
  Serial.print(jam);
  Serial.print(':');
  Serial.print(menit);
  Serial.print(':');
  Serial.print(detik);
  Serial.println();
  delay(1000);
}
