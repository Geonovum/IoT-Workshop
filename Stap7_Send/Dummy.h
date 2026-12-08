void setupSensor() {
  Serial.println("[Dummy] Device connected over nothing");
}

void loopSensor() {
  const static uint datastreamId = 99;

  transmitValue(42, "UoM", datastreamId);
}
