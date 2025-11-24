
const int digitalThreshold = 100;  // values below 100 are considered LOW (0), above are HIGH (1)

void setup() {
  // Initialize LED_BUILTIN and pin 13 as outputs for the gripper
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(13, OUTPUT);
  pinMode(7, OUTPUT);

  // Start serial communication at 9600 baud
  Serial.begin(9600);
}

void loop() {
  // Process any incoming serial command (GRIP or RELEASE)
  if (Serial.available() > 0) {
    String command = Serial.readStringUntil('\n');
    // Execute gripper commands (without sending extra text so ROS only sees sensor data)
    if (command == "GRIP") {
      digitalWrite(LED_BUILTIN, HIGH);
      digitalWrite(13, HIGH);
    } else if (command == "RELEASE") {
      digitalWrite(LED_BUILTIN, LOW);
      digitalWrite(13, LOW);
    } else if (command == "ENGAGE_STOP") { // This is for the stop bar actuator to engage/release to pause/resume the dishwasher
      digitalWrite(7, HIGH);
    } else if (command == "DISENGAGE_STOP") {
      digitalWrite(7, LOW);
    }
  }

  // Read the analog sensor value from A1
  int sensorValue = analogRead(A3);
  // Serial.println(sensorValue);
  
  // Interpret the analog reading as a digital state (0 or 1) using our threshold
  int currentDigitalState = (sensorValue < digitalThreshold) ? 0 : 1;

  // Use a static variable to store the previous digital state
  static int previousDigitalState = -1; // initialize with a sentinel value

  // Only print if the digital state has changed (transition from 0 to nonzero or vice versa)
  if (currentDigitalState != previousDigitalState) {
    Serial.println(sensorValue);
    previousDigitalState = currentDigitalState;
  }
  
  // A shorter delay may help capture transitions more responsively
  delay(50);  // Adjust this value if you need faster or slower updates
}