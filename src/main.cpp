#include <Arduino.h>

// Sensor structure
struct SensorData {
  char mac[18];          // MAC address
  char name[16];         // Sensor name
  int16_t rssi[10];      // Store last 10 RSSI readings
  uint8_t rssi_count;    // Number of RSSI readings stored
  float temperature;     // Latest temperature
  uint16_t battery;      // Latest battery (mV)
  int16_t x_min, x_max;  // X range
  int16_t y_min, y_max;  // Y range
  int16_t z_min, z_max;  // Z range
  bool initialized;      // First time flag for ranges
  bool active;           // Active status
  unsigned long last_seen; // Last time sensor was seen (millis)
};

#define MAX_SENSORS 20
#define DEACTIVATE_TIMEOUT 300000  // 5 minutes in milliseconds (5 * 60 * 1000)

SensorData sensors[MAX_SENSORS];
uint8_t sensor_count = 0;

// Function to find sensor index by MAC
int findSensorIndex(String mac) {
  for (int i = 0; i < sensor_count; i++) {
    if (String(sensors[i].mac) == mac) {
      return i;
    }
  }
  return -1;
}

// Function to add new sensor
int addNewSensor(String mac, String name) {
  if (sensor_count >= MAX_SENSORS) {
    Serial.println("Max sensors reached!");
    return -1;
  }
  
  int idx = sensor_count;
  strcpy(sensors[idx].mac, mac.c_str());
  strcpy(sensors[idx].name, name.c_str());
  sensors[idx].rssi_count = 0;
  sensors[idx].initialized = false;
  sensors[idx].active = true;
  sensors[idx].last_seen = millis();
  sensor_count++;
  return idx;
}

// Main function to update sensor data
void updateSensor(String mac, String name, int rssi, float temp, uint16_t batt, int16_t x, int16_t y, int16_t z) {
    
    int idx = findSensorIndex(mac);
    
    // If sensor doesn't exist, add new
    if (idx == -1) {
        idx = addNewSensor(mac, name);
        if (idx == -1) return;
    }
    
    // Update name (in case it changed)
    strcpy(sensors[idx].name, name.c_str());
    
    // Mark as active and update timestamp
    sensors[idx].active = true;
    sensors[idx].last_seen = millis();
    
    // Update RSSI (circular buffer - store last 10)
    if (sensors[idx].rssi_count < 10) {
        sensors[idx].rssi[sensors[idx].rssi_count++] = rssi;
    } else {
        // Shift left and add new at end
        for (int i = 0; i < 9; i++) {
        sensors[idx].rssi[i] = sensors[idx].rssi[i+1];
        }
        sensors[idx].rssi[9] = rssi;
    }
    
    // Update latest temperature and battery
    sensors[idx].temperature = temp;
    sensors[idx].battery = batt;
    
    // Update X, Y, Z ranges with min/max logic
    if (!sensors[idx].initialized) {
        // First time - set all ranges to current values
        sensors[idx].x_min = x;
        sensors[idx].x_max = x;
        sensors[idx].y_min = y;
        sensors[idx].y_max = y;
        sensors[idx].z_min = z;
        sensors[idx].z_max = z;
        sensors[idx].initialized = true;
    } else {
        // Update X range
        if (x < sensors[idx].x_min) sensors[idx].x_min = x;
        if (x > sensors[idx].x_max) sensors[idx].x_max = x;
        
        // Update Y range
        if (y < sensors[idx].y_min) sensors[idx].y_min = y;
        if (y > sensors[idx].y_max) sensors[idx].y_max = y;
        
        // Update Z range
        if (z < sensors[idx].z_min) sensors[idx].z_min = z;
        if (z > sensors[idx].z_max) sensors[idx].z_max = z;
    }
}

// Print all sensors in table format
void printSensors() {
  Serial.println("\n+------------------+--------------+--------+----------+-------+--------+------------------+------------------+------------------+");
  Serial.println("| MAC Address      | Name         | Status | RSSI(10) | Temp  | Battery| X Range          | Y Range          | Z Range          |");
  Serial.println("+------------------+--------------+--------+----------+-------+--------+------------------+------------------+------------------+");
  
  for (int i = 0; i < sensor_count; i++) {
    // Get latest RSSI
    int latest_rssi = sensors[i].rssi_count > 0 ? sensors[i].rssi[sensors[i].rssi_count - 1] : 0;
    
    // Print MAC
    Serial.print("| ");
    Serial.print(sensors[i].mac);
    Serial.print(" | ");
    
    // Print Name (pad with spaces)
    Serial.print(sensors[i].name);
    for (int j = strlen(sensors[i].name); j < 12; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print Status
    if (sensors[i].active) {
      Serial.print("Active   | ");
    } else {
      Serial.print("Inactive | ");
    }
    
    // Print RSSI count
    Serial.print(sensors[i].rssi_count);
    Serial.print("/10      | ");
    
    // Print Temperature
    char temp_str[6];
    dtostrf(sensors[i].temperature, 4, 1, temp_str);
    Serial.print(temp_str);
    Serial.print(" | ");
    
    // Print Battery
    Serial.print(sensors[i].battery);
    Serial.print("  | ");
    
    // Print X Range
    char x_range[16];
    sprintf(x_range, "%d-%d", sensors[i].x_min, sensors[i].x_max);
    Serial.print(x_range);
    for (int j = strlen(x_range); j < 16; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print Y Range
    char y_range[16];
    sprintf(y_range, "%d-%d", sensors[i].y_min, sensors[i].y_max);
    Serial.print(y_range);
    for (int j = strlen(y_range); j < 16; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print Z Range
    char z_range[16];
    sprintf(z_range, "%d-%d", sensors[i].z_min, sensors[i].z_max);
    Serial.print(z_range);
    for (int j = strlen(z_range); j < 16; j++) Serial.print(" ");
    Serial.println(" |");
  }
  Serial.println("+------------------+--------------+--------+----------+-------+--------+------------------+------------------+------------------+");
}


// Function to check and deactivate inactive sensors
void checkInactiveSensors() {
  unsigned long current_time = millis();
  bool any_deactivated = false;
  
  for (int i = 0; i < sensor_count; i++) {
    if (sensors[i].active) {
      unsigned long time_since_last_seen = current_time - sensors[i].last_seen;
      
      // Check if timeout exceeded (handle millis() overflow)
      if (time_since_last_seen > DEACTIVATE_TIMEOUT || time_since_last_seen > DEACTIVATE_TIMEOUT + 10000) {
        sensors[i].active = false;
        any_deactivated = true;
        Serial.print("Sensor deactivated: ");
        Serial.print(sensors[i].name);
        Serial.print(" (");
        Serial.print(sensors[i].mac);
        Serial.println(") - No data for 5 minutes");
      }
    }
  }
  
  if (any_deactivated) {
    printSensors(); // Print updated table
  }
}

// Function to clear all data
void clearAllData() {
  Serial.println("\n=== CLEARING ALL SENSOR DATA ===");
  sensor_count = 0;
  
  // Clear all sensor data
  for (int i = 0; i < MAX_SENSORS; i++) {
    sensors[i].rssi_count = 0;
    sensors[i].initialized = false;
    sensors[i].active = false;
    sensors[i].last_seen = 0;
    sensors[i].temperature = 0;
    sensors[i].battery = 0;
    sensors[i].x_min = 0;
    sensors[i].x_max = 0;
    sensors[i].y_min = 0;
    sensors[i].y_max = 0;
    sensors[i].z_min = 0;
    sensors[i].z_max = 0;
    memset(sensors[i].mac, 0, sizeof(sensors[i].mac));
    memset(sensors[i].name, 0, sizeof(sensors[i].name));
    memset(sensors[i].rssi, 0, sizeof(sensors[i].rssi));
  }
  
  Serial.println("All sensor data cleared successfully!");
  Serial.println("Memory freed: " + String(MAX_SENSORS * sizeof(SensorData)) + " bytes");
}

// Function to clear data for a specific sensor
void clearSensorData(String mac) {
  int idx = findSensorIndex(mac);
  if (idx == -1) {
    Serial.println("Sensor not found!");
    return;
  }
  
  Serial.print("Clearing data for: ");
  Serial.println(sensors[idx].name);
  
  // Remove sensor by shifting all subsequent sensors
  for (int i = idx; i < sensor_count - 1; i++) {
    sensors[i] = sensors[i + 1];
  }
  sensor_count--;
  
  Serial.println("Sensor removed successfully!");
}

// Function to reactivate a sensor
void reactivateSensor(String mac) {
  int idx = findSensorIndex(mac);
  if (idx == -1) {
    Serial.println("Sensor not found!");
    return;
  }
  
  sensors[idx].active = true;
  sensors[idx].last_seen = millis();
  Serial.print("Sensor reactivated: ");
  Serial.println(sensors[idx].name);
}


// Function to print all RSSI readings
void printAllRSSITable() {
  Serial.println("\n=== RSSI Readings (Last 10) ===");
  Serial.println("+------------------+--------------+----------------------------------------+");
  Serial.println("| MAC Address      | Name         | RSSI Readings (Latest → Oldest)        |");
  Serial.println("+------------------+--------------+----------------------------------------+");
  
  for (int i = 0; i < sensor_count; i++) {
    // Print MAC
    Serial.print("| ");
    Serial.print(sensors[i].mac);
    Serial.print(" | ");
    
    // Print Name
    Serial.print(sensors[i].name);
    for (int j = strlen(sensors[i].name); j < 12; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print RSSI readings (latest to oldest)
    if (sensors[i].rssi_count > 0) {
      for (int j = sensors[i].rssi_count - 1; j >= 0; j--) {
        Serial.print(sensors[i].rssi[j]);
        if (j > 0) Serial.print(", ");
      }
    } else {
      Serial.print("No data");
    }
    
    // Pad with spaces for alignment
    int len = 40 - (sensors[i].rssi_count * 5); // Approximate padding
    if (len > 0) {
      for (int j = 0; j < len; j++) Serial.print(" ");
    }
    Serial.println(" |");
  }
  Serial.println("+------------------+--------------+----------------------------------------+");
}

// Function to print sensor statistics
void printSensorStats() {
  Serial.println("\n=== Sensor Statistics ===");
  Serial.println("Total Sensors: " + String(sensor_count));
  
  int active_count = 0;
  int inactive_count = 0;
  
  for (int i = 0; i < sensor_count; i++) {
    if (sensors[i].active) active_count++;
    else inactive_count++;
  }
  
  Serial.println("Active Sensors: " + String(active_count));
  Serial.println("Inactive Sensors: " + String(inactive_count));
  Serial.println("Max Sensors: " + String(MAX_SENSORS));
  Serial.println("Memory Used: " + String(sensor_count * sizeof(SensorData)) + " bytes");
  Serial.println("Memory Free: " + String((MAX_SENSORS - sensor_count) * sizeof(SensorData)) + " bytes");
}

// Example simulation
void simulateSensorData() {
  static int counter = 0;
  counter++;
  
  // Simulate sensor 1
  int x = -1024 + (counter % 200);
  int y = -1024 + (counter % 300);
  int z = -1024 + (counter % 400);
  updateSensor("AA:BB:CC:DD:EE:01", "Sensor1", -23 - (counter % 10), 
               25.0 + (counter % 5), 3010 - (counter % 50), x, y, z);
  
  // Simulate sensor 2
  updateSensor("AA:BB:CC:DD:EE:02", "Sensor2", -22 - (counter % 8), 
               23.0 + (counter % 3), 2940 - (counter % 30),
               100 + (counter % 100), 300 + (counter % 100), 500 + (counter % 100));
  
  // Add sensor 3 occasionally
  if (counter % 5 == 0) {
    updateSensor("AA:BB:CC:DD:EE:03", "Sensor3", -26 - (counter % 12), 
                 25.0 + (counter % 4), 3000 - (counter % 40),
                 -10 + (counter % 50), 210 + (counter % 50), 430 + (counter % 50));
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("\n=== BLE Sensor Table Manager ===");
  Serial.println("Auto-deactivation timeout: 5 minutes");
  
  // Initialize with sample data
  updateSensor("AA:BB:CC:DD:EE:01", "Sensor1", -23, 25.0, 3010, -1024, -1024, -1024);
  updateSensor("AA:BB:CC:DD:EE:02", "Sensor2", -22, 23.0, 2940, 100, 300, 500);
  
  printSensors();
  printSensorStats();
}

void loop() {
  // Simulate new BLE data every 3 seconds
  delay(3000);
  
  Serial.println("\n=== New Data Received ===");
  simulateSensorData();
  
  // Check for inactive sensors (every loop)
  checkInactiveSensors();
  
  // Print updated table
  printSensors();
  
  // Print RSSI table (optional)
  printAllRSSITable();
  
  // Print statistics (optional)
  // printSensorStats();
  
  // Example: Test clear function after some time
  static int loop_count = 0;
  loop_count++;
  
  // After 30 seconds, clear all data (example)
  if (loop_count == 10) {  // 10 * 3 seconds = 30 seconds
    // clearAllData();  // Uncomment to test clear function
  }
}