
#include <Arduino.h>

// #include "Config.h"
#include "network.h"

#include <Preferences.h>

Preferences preferences;


#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <BLEEddystoneTLM.h>
#include <BLEBeacon.h>
#include <BLEKBeacon.h>


const char* knownSensors[] = {
    "bc:57:29:19:42:97",
    "bc:57:29:19:42:89",
    "bc:57:29:19:42:84",
    "bc:57:29:19:42:8d"
};

const size_t NUM_SENSORS = sizeof(knownSensors) / sizeof(knownSensors[0]);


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


SensorData sensors[MAX_SENSORS];
uint8_t sensor_count = 0;


///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////

// Function to save known sensors to Preferences
void saveKnownSensors() {
    preferences.begin("sensors", false);
    
    // Save count
    preferences.putUInt("count", NUM_SENSORS);
    
    // Save each MAC address
    for (size_t i = 0; i < NUM_SENSORS; i++) {
        String key = "mac" + String(i);
        preferences.putString(key.c_str(), knownSensors[i]);
    }
    
    preferences.end();
    Serial.println("✅ Known sensors saved to Preferences");
}

// Function to load known sensors from Preferences
void loadKnownSensors() {
    preferences.begin("sensors", true);
    
    // Check if we have stored data
    if (preferences.isKey("count")) {
        uint32_t count = preferences.getUInt("count", 0);
        
        // Rebuild the knownSensors array
        // First, free existing memory (if allocated dynamically)
        // Since knownSensors is static const, we need to use a different approach
        
        // We'll store in a separate dynamic list
        Serial.printf("Loading %d sensors from Preferences\n", count);
        
        // Clear existing knownSensors list
        // We need to maintain a dynamic list instead of static array
        // See updated approach below
    }
    
    preferences.end();
}



// Initialize from Preferences
void initKnownSensors() {
    preferences.begin("sensors", true);
    
    if (preferences.isKey("count")) {
        uint32_t count = preferences.getUInt("count", 0);
        
        // Load sensors from Preferences
        for (uint32_t i = 0; i < count; i++) {
            String key = "mac" + String(i);
            String mac = preferences.getString(key.c_str(), "");
            if (mac.length() > 0) {
                knownSensorsList.push_back(mac);
                Serial.printf("Loaded sensor %d: %s\n", i, mac.c_str());
            }
        }
    } else {
        // First boot - load default sensors
        preferences.end();
        preferences.begin("sensors", false);
        
        for (size_t i = 0; i < NUM_SENSORS; i++) {
            knownSensorsList.push_back(knownSensors[i]);
            String key = "mac" + String(i);
            preferences.putString(key.c_str(), knownSensors[i]);
        }
        preferences.putUInt("count", NUM_SENSORS);
        Serial.printf("Initialized with %d default sensors\n", NUM_SENSORS);
    }
    
    preferences.end();
    Serial.printf("✅ Loaded %d known sensors\n", knownSensorsList.size());
}

// Save current list to Preferences
void saveKnownSensorsList() {
    preferences.begin("sensors", false);
    
    preferences.putUInt("count", knownSensorsList.size());
    
    for (size_t i = 0; i < knownSensorsList.size(); i++) {
        String key = "mac" + String(i);
        preferences.putString(key.c_str(), knownSensorsList[i]);
    }
    
    preferences.end();
    Serial.println("✅ Known sensors saved to Preferences");
}

// Update isKnownSensor to use dynamic list
bool isKnownSensor(BLEAdvertisedDevice* device) {
    std::string mac = device->getAddress().toString();
    for (size_t i = 0; i < knownSensorsList.size(); i++) {
        if (mac == knownSensorsList[i].c_str()) return true;
    }
    return false;
}

// Add this function for MQTT commands
bool addKnownSensor(String mac) {
    // Validate MAC format (optional)
    mac.toLowerCase();
    
    // Check if already exists
    for (size_t i = 0; i < knownSensorsList.size(); i++) {
        if (knownSensorsList[i] == mac) {
            Serial.printf("⚠️ MAC %s already in list\n", mac.c_str());
            return false;
        }
    }
    
    // Add to list
    knownSensorsList.push_back(mac);
    saveKnownSensorsList();
    
    Serial.printf("✅ Added MAC %s to known sensors\n", mac.c_str());
    return true;
}

bool removeKnownSensor(String mac) {
    mac.toLowerCase();
    
    for (size_t i = 0; i < knownSensorsList.size(); i++) {
        if (knownSensorsList[i] == mac) {
            knownSensorsList.erase(knownSensorsList.begin() + i);
            saveKnownSensorsList();
            Serial.printf("✅ Removed MAC %s from known sensors\n", mac.c_str());
            return true;
        }
    }
    
    Serial.printf("⚠️ MAC %s not found in list\n", mac.c_str());
    return false;
}

///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////

int scanTime = 5; // In seconds
BLEScan *pBLEScan;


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

void printSensors() {
  // Print header with full table including all RSSI columns
  Serial.println("\n+------------------+--------------+--------+----------+----------+----------+----------+----------+----------+----------+----------+----------+-------+--------+------------------+------------------+------------------+");
  Serial.println("| MAC Address      | Name         | Status | RSSI #1  | RSSI #2  | RSSI #3  | RSSI #4  | RSSI #5  | RSSI #6  | RSSI #7  | RSSI #8  | RSSI #9  | RSSI #10| Temp  | Battery| X Range          | Y Range          | Z Range          |");
  Serial.println("+------------------+--------------+--------+----------+----------+----------+----------+----------+----------+----------+----------+----------+----------+-------+--------+------------------+------------------+------------------+");
  
  for (int i = 0; i < sensor_count; i++) {
    // Print MAC
    Serial.print("| ");
    Serial.print(sensors[i].mac);
    Serial.print(" | ");
    
    // Print Name (pad with spaces to 12 chars)
    Serial.print(sensors[i].name);
    int name_len = strlen(sensors[i].name);
    for (int j = name_len; j < 12; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print Status
    if (sensors[i].active) {
      Serial.print("Active   | ");
    } else {
      Serial.print("Inactive | ");
    }
    
    // Print all RSSI readings (10 columns)
    for (int j = 0; j < 10; j++) {
      if (j < sensors[i].rssi_count) {
        Serial.print(sensors[i].rssi[j]);
        // Pad with spaces for alignment
        if (sensors[i].rssi[j] >= 0) {
          Serial.print("      | ");
        } else if (sensors[i].rssi[j] >= -9) {
          Serial.print("     | ");
        } else if (sensors[i].rssi[j] >= -120) {
          Serial.print("    | ");
        } else {
          Serial.print("   | ");
        }
      } else {
        Serial.print("       | ");
      }
    }
    
    // Print Temperature with 1 decimal place
    char temp_str[8];
    dtostrf(sensors[i].temperature, 5, 1, temp_str);
    Serial.print(temp_str);
    Serial.print(" | ");
    
    // Print Battery
    char batt_str[8];
    sprintf(batt_str, "%4d", sensors[i].battery);
    Serial.print(batt_str);
    Serial.print("  | ");
    
    // Print X Range
    char x_range[18];
    sprintf(x_range, "%6d-%6d", sensors[i].x_min, sensors[i].x_max);
    Serial.print(x_range);
    Serial.print(" | ");
    
    // Print Y Range
    char y_range[18];
    sprintf(y_range, "%6d-%6d", sensors[i].y_min, sensors[i].y_max);
    Serial.print(y_range);
    Serial.print(" | ");
    
    // Print Z Range
    char z_range[18];
    sprintf(z_range, "%6d-%6d", sensors[i].z_min, sensors[i].z_max);
    Serial.print(z_range);
    Serial.println(" |");
  }
  // Print bottom border
  Serial.println("+------------------+--------------+--------+----------+----------+----------+----------+----------+----------+----------+----------+----------+----------+-------+--------+------------------+------------------+------------------+");
}

void publishSensorData() {

    for (int i = 0; i < sensor_count; i++) {

        // --------------------------------------------------
        // Build MQTT payload
        // --------------------------------------------------
        String payload = "";

        // Gateway ID
        payload += String(gatewayID);
        payload += ",";

        // Sensor MAC
        payload += String(sensors[i].mac);
        payload += ",";

        // --------------------------------------------------
        // RSSI #1 to RSSI #10
        // --------------------------------------------------
        for (int j = 0; j < 10; j++) {

            if (j < sensors[i].rssi_count) {
                payload += String(sensors[i].rssi[j]);
            } else {
                // Missing RSSI value
                payload += "-127";
            }

            // Comma after every RSSI
            payload += ",";
        }

        // --------------------------------------------------
        // Temperature
        // --------------------------------------------------
        payload += String(sensors[i].temperature, 2);
        payload += ",";

        // --------------------------------------------------
        // Battery
        // --------------------------------------------------
        payload += String(sensors[i].battery);
        payload += ",";

        // --------------------------------------------------
        // Z minimum
        // --------------------------------------------------
        payload += String(sensors[i].z_min);
        payload += ",";

        // --------------------------------------------------
        // Z maximum
        // --------------------------------------------------
        payload += String(sensors[i].z_max);

        // --------------------------------------------------
        // Publish
        // --------------------------------------------------
        Serial.println();
        Serial.println("========================================");
        Serial.println("MQTT Sensor Publish");
        Serial.println("========================================");
        Serial.print("Topic   : ");
        Serial.println(mqtt_topic);
        Serial.print("Payload : ");
        Serial.println(payload);

        if (client.connected()) {

            bool success = client.publish(
                mqtt_topic,
                payload.c_str()
            );

            if (success) {
                Serial.println("MQTT    : Published successfully");
            } else {
                Serial.println("MQTT    : Publish FAILED");
            }

        } else {
            Serial.println("MQTT    : Not connected");
        }

        Serial.println("========================================");

        // Small delay between sensors
        delay(50);
    }
}

// Function to print processed table with key statistics
/*
void printProcessedTable() {
  Serial.println("\n=== PROCESSED SENSOR DATA TABLE ===");
  Serial.println("+------------------+--------------+--------+----------+----------+-----------+----------+-------+--------+----------+----------+----------+----------+----------+----------+");
  Serial.println("| MAC Address      | Name         | Status | Max RSSI | Min RSSI | Avg RSSI  | RSSI Count| Temp  | Battery| Min X    | Max X    | Min Y    | Max Y    | Min Z    | Max Z    |");
  Serial.println("+------------------+--------------+--------+----------+----------+-----------+----------+-------+--------+----------+----------+----------+----------+----------+----------+");
  
  for (int i = 0; i < sensor_count; i++) {
    // Calculate max, min, and average RSSI (removing spikes ±10)
    int max_rssi = -1000;
    int min_rssi = 0;
    int avg_rssi = 0;
    int sum_rssi = 0;
    int valid_count = 0;
    
    if (sensors[i].rssi_count > 0) {
      // First pass: find max and min
      max_rssi = sensors[i].rssi[0];
      min_rssi = sensors[i].rssi[0];
      
      for (int j = 1; j < sensors[i].rssi_count; j++) {
        if (sensors[i].rssi[j] > max_rssi) max_rssi = sensors[i].rssi[j];
        if (sensors[i].rssi[j] < min_rssi) min_rssi = sensors[i].rssi[j];
      }
      
      // Second pass: calculate average excluding spikes (±10 from mean)
      // First, calculate preliminary mean
      long preliminary_sum = 0;
      for (int j = 0; j < sensors[i].rssi_count; j++) {
        preliminary_sum += sensors[i].rssi[j];
      }
      int preliminary_mean = preliminary_sum / sensors[i].rssi_count;
      
      // Now calculate average excluding values that deviate by ±10 or more
      for (int j = 0; j < sensors[i].rssi_count; j++) {
        int deviation = sensors[i].rssi[j] - preliminary_mean;
        if (deviation > 10 || deviation < -10) {
          // This is a spike, skip it
          continue;
        } else {
          sum_rssi += sensors[i].rssi[j];
          valid_count++;
        }
      }
      
      // If all values were spikes, use the mean of all values
      if (valid_count == 0) {
        avg_rssi = preliminary_mean;
      } else {
        avg_rssi = sum_rssi / valid_count;
      }
      
    } else {
      max_rssi = 0;
      min_rssi = 0;
      avg_rssi = 0;
    }
    
    // Print MAC
    Serial.print("| ");
    Serial.print(sensors[i].mac);
    Serial.print(" | ");
    
    // Print Name (pad with spaces to 12 chars)
    Serial.print(sensors[i].name);
    int name_len = strlen(sensors[i].name);
    for (int j = name_len; j < 12; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print Status
    if (sensors[i].active) {
      Serial.print("Active   | ");
    } else {
      Serial.print("Inactive | ");
    }
    
    // Print Max RSSI
    char max_rssi_str[8];
    sprintf(max_rssi_str, "%6d", max_rssi);
    Serial.print(max_rssi_str);
    Serial.print(" | ");
    
    // Print Min RSSI
    char min_rssi_str[8];
    sprintf(min_rssi_str, "%6d", min_rssi);
    Serial.print(min_rssi_str);
    Serial.print(" | ");
    
    // Print Average RSSI
    char avg_rssi_str[8];
    sprintf(avg_rssi_str, "%6d", avg_rssi);
    Serial.print(avg_rssi_str);
    Serial.print(" | ");
    
    // Print RSSI Count
    Serial.print("   ");
    Serial.print(sensors[i].rssi_count);
    Serial.print("/10    | ");
    
    // Print Temperature with 1 decimal place
    char temp_str[8];
    dtostrf(sensors[i].temperature, 5, 1, temp_str);
    Serial.print(temp_str);
    Serial.print(" | ");
    
    // Print Battery
    char batt_str[8];
    sprintf(batt_str, "%4d", sensors[i].battery);
    Serial.print(batt_str);
    Serial.print("  | ");
    
    // Print Min X
    char min_x_str[8];
    sprintf(min_x_str, "%6d", sensors[i].x_min);
    Serial.print(min_x_str);
    Serial.print(" | ");
    
    // Print Max X
    char max_x_str[8];
    sprintf(max_x_str, "%6d", sensors[i].x_max);
    Serial.print(max_x_str);
    Serial.print(" | ");
    
    // Print Min Y
    char min_y_str[8];
    sprintf(min_y_str, "%6d", sensors[i].y_min);
    Serial.print(min_y_str);
    Serial.print(" | ");
    
    // Print Max Y
    char max_y_str[8];
    sprintf(max_y_str, "%6d", sensors[i].y_max);
    Serial.print(max_y_str);
    Serial.print(" | ");
    
    // Print Min Z
    char min_z_str[8];
    sprintf(min_z_str, "%6d", sensors[i].z_min);
    Serial.print(min_z_str);
    Serial.print(" | ");
    
    // Print Max Z
    char max_z_str[8];
    sprintf(max_z_str, "%6d", sensors[i].z_max);
    Serial.print(max_z_str);
    Serial.println(" |");
  }
  Serial.println("+------------------+--------------+--------+----------+----------+-----------+----------+-------+--------+----------+----------+----------+----------+----------+----------+");
}
*/

void printProcessedTable() {
  Serial.println("\n=== PROCESSED SENSOR DATA TABLE ===");
  Serial.println("+------------------+--------------+--------+----------+----------+-----------+----------+-------+--------+----------+----------+----------+----------+----------+----------+");
  Serial.println("| MAC Address      | Name         | Status | Max RSSI | Min RSSI | Avg RSSI  | RSSI Count| Temp  | Battery| Min X    | Max X    | Min Y    | Max Y    | Min Z    | Max Z    |");
  Serial.println("+------------------+--------------+--------+----------+----------+-----------+----------+-------+--------+----------+----------+----------+----------+----------+----------+");
  
  for (int i = 0; i < sensor_count; i++) {
    int max_rssi = 0;
    int min_rssi = 0;
    int avg_rssi = 0;
    
    if (sensors[i].rssi_count > 0) {
      int count = sensors[i].rssi_count;
      int16_t* readings = sensors[i].rssi;
      
      // Create a copy for sorting
      int temp[MAX_READINGS];
      for (int j = 0; j < count; j++) temp[j] = readings[j];
      
      // Sort temp array to find median
      for (int j = 0; j < count - 1; j++) {
        for (int k = j + 1; k < count; k++) {
          if (temp[j] > temp[k]) {
            int swap = temp[j];
            temp[j] = temp[k];
            temp[k] = swap;
          }
        }
      }
      
      // Calculate median
      int median = temp[count / 2];
      
      // Calculate absolute deviations from median
      int deviations[MAX_READINGS];
      for (int j = 0; j < count; j++) {
        deviations[j] = abs(readings[j] - median);
      }
      
      // Sort deviations
      for (int j = 0; j < count - 1; j++) {
        for (int k = j + 1; k < count; k++) {
          if (deviations[j] > deviations[k]) {
            int swap = deviations[j];
            deviations[j] = deviations[k];
            deviations[k] = swap;
          }
        }
      }
      
      // Calculate MAD (Median Absolute Deviation)
      int mad = deviations[count / 2];
      int threshold = mad * 2;  // 2xMAD threshold
      
      // First pass: Identify outliers (readings beyond 2xMAD)
      bool isOutlier[MAX_READINGS];
      int outlierCount = 0;
      for (int j = 0; j < count; j++) {
        if (abs(readings[j] - median) > threshold) {
          isOutlier[j] = true;
          outlierCount++;
        } else {
          isOutlier[j] = false;
        }
      }
      
      // If all values are outliers, use all readings
      if (outlierCount == count) {
        // Use all readings
        max_rssi = readings[0];
        min_rssi = readings[0];
        long sum = 0;
        for (int j = 0; j < count; j++) {
          if (readings[j] > max_rssi) max_rssi = readings[j];
          if (readings[j] < min_rssi) min_rssi = readings[j];
          sum += readings[j];
        }
        avg_rssi = sum / count;
      } else {
        // Use only non-outlier values (within 2xMAD)
        long sum = 0;
        int validCount = 0;
        bool firstValid = true;
        
        for (int j = 0; j < count; j++) {
          if (!isOutlier[j]) {
            sum += readings[j];
            validCount++;
            
            if (firstValid) {
              max_rssi = readings[j];
              min_rssi = readings[j];
              firstValid = false;
            } else {
              if (readings[j] > max_rssi) max_rssi = readings[j];
              if (readings[j] < min_rssi) min_rssi = readings[j];
            }
          }
        }
        
        avg_rssi = sum / validCount;
      }
    }
    
    // Print MAC
    Serial.print("| ");
    Serial.print(sensors[i].mac);
    Serial.print(" | ");
    
    // Print Name (pad with spaces to 12 chars)
    Serial.print(sensors[i].name);
    int name_len = strlen(sensors[i].name);
    for (int j = name_len; j < 12; j++) Serial.print(" ");
    Serial.print(" | ");
    
    // Print Status
    if (sensors[i].active) {
      Serial.print("Active   | ");
    } else {
      Serial.print("Inactive | ");
    }
    
    // Print Max RSSI
    char max_rssi_str[8];
    sprintf(max_rssi_str, "%6d", max_rssi);
    Serial.print(max_rssi_str);
    Serial.print(" | ");
    
    // Print Min RSSI
    char min_rssi_str[8];
    sprintf(min_rssi_str, "%6d", min_rssi);
    Serial.print(min_rssi_str);
    Serial.print(" | ");
    
    // Print Average RSSI
    char avg_rssi_str[8];
    sprintf(avg_rssi_str, "%6d", avg_rssi);
    Serial.print(avg_rssi_str);
    Serial.print(" | ");
    
    // Print RSSI Count
    Serial.print("   ");
    Serial.print(sensors[i].rssi_count);
    Serial.print("/10    | ");
    
    // Print Temperature with 1 decimal place
    char temp_str[8];
    dtostrf(sensors[i].temperature, 5, 1, temp_str);
    Serial.print(temp_str);
    Serial.print(" | ");
    
    // Print Battery
    char batt_str[8];
    sprintf(batt_str, "%4d", sensors[i].battery);
    Serial.print(batt_str);
    Serial.print("  | ");
    
    // Print Min X
    char min_x_str[8];
    sprintf(min_x_str, "%6d", sensors[i].x_min);
    Serial.print(min_x_str);
    Serial.print(" | ");
    
    // Print Max X
    char max_x_str[8];
    sprintf(max_x_str, "%6d", sensors[i].x_max);
    Serial.print(max_x_str);
    Serial.print(" | ");
    
    // Print Min Y
    char min_y_str[8];
    sprintf(min_y_str, "%6d", sensors[i].y_min);
    Serial.print(min_y_str);
    Serial.print(" | ");
    
    // Print Max Y
    char max_y_str[8];
    sprintf(max_y_str, "%6d", sensors[i].y_max);
    Serial.print(max_y_str);
    Serial.print(" | ");
    
    // Print Min Z
    char min_z_str[8];
    sprintf(min_z_str, "%6d", sensors[i].z_min);
    Serial.print(min_z_str);
    Serial.print(" | ");
    
    // Print Max Z
    char max_z_str[8];
    sprintf(max_z_str, "%6d", sensors[i].z_max);
    Serial.print(max_z_str);
    Serial.println(" |");
  }
  Serial.println("+------------------+--------------+--------+----------+----------+-----------+----------+-------+--------+----------+----------+----------+----------+----------+----------+");
}

// MQTT publish function
void mqttPublish() {
    Serial.println("\n=== PUBLISHING SENSOR DATA TO MQTT ===");
    
    // Get gateway ID (use ESP32 MAC address as unique identifier)
    // String gatewayID = WiFi.macAddress();
    // gatewayID.replace(":", "");
    
    int published_count = 0;
    
    // Publish each sensor's data
    for (int i = 0; i < sensor_count; i++) {
        // Calculate RSSI statistics
        int max_rssi = -1000;
        int min_rssi = 0;
        int avg_rssi = 0;
        int sum_rssi = 0;
        int valid_count = 0;
        
        if (sensors[i].rssi_count > 0) {
            // First pass: find max and min
            max_rssi = sensors[i].rssi[0];
            min_rssi = sensors[i].rssi[0];
            
            for (int j = 1; j < sensors[i].rssi_count; j++) {
                if (sensors[i].rssi[j] > max_rssi) max_rssi = sensors[i].rssi[j];
                if (sensors[i].rssi[j] < min_rssi) min_rssi = sensors[i].rssi[j];
            }
            
            // Second pass: calculate average excluding spikes (±10 from mean)
            long preliminary_sum = 0;
            for (int j = 0; j < sensors[i].rssi_count; j++) {
                preliminary_sum += sensors[i].rssi[j];
            }
            int preliminary_mean = preliminary_sum / sensors[i].rssi_count;
            
            // Now calculate average excluding values that deviate by ±10 or more
            for (int j = 0; j < sensors[i].rssi_count; j++) {
                int deviation = sensors[i].rssi[j] - preliminary_mean;
                if (deviation > 10 || deviation < -10) {
                    continue;
                } else {
                    sum_rssi += sensors[i].rssi[j];
                    valid_count++;
                }
            }
            
            if (valid_count == 0) {
                avg_rssi = preliminary_mean;
            } else {
                avg_rssi = sum_rssi / valid_count;
            }
        } else {
            max_rssi = 0;
            min_rssi = 0;
            avg_rssi = 0;
        }
        
        // Format the data string
        // DATA-FORMAT: gatewayID,mac,name,status,min_rssi,max_rssi,avg_rssi,rssi_count,temp,batt,min_x,max_x,min_y,max_y,min_z,max_z
        String status = sensors[i].active ? "Active" : "Inactive";
        
        String payload = String(gatewayID) + "," +
                        String(sensors[i].mac) + "," +
                        String(sensors[i].name) + "," +
                        status + "," +
                        String(min_rssi) + "," +
                        String(max_rssi) + "," +
                        String(avg_rssi) + "," +
                        String(sensors[i].rssi_count) + "," +
                        String(sensors[i].temperature, 2) + "," +
                        String(sensors[i].battery) + "," +
                        String(sensors[i].x_min) + "," +
                        String(sensors[i].x_max) + "," +
                        String(sensors[i].y_min) + "," +
                        String(sensors[i].y_max) + "," +
                        String(sensors[i].z_min) + "," +
                        String(sensors[i].z_max);
        
        // Publish to MQTT
        // String topic = "sensors/data";
        
        if (client.publish(mqtt_topic, payload.c_str())) {
            published_count++;
            Serial.printf("✅ Published sensor %d: %s\n", i, sensors[i].mac);
            
            // Optional: Print payload for debugging
            Serial.printf("   Payload: %s\n", payload.c_str());
        } else {
            Serial.printf("❌ Failed to publish sensor %d: %s\n", i, sensors[i].mac);
        }
        
        // Small delay between publishes to avoid overwhelming the broker
        delay(10);
    }
    
    Serial.printf("✅ Published %d/%d sensors to MQTT\n", published_count, sensor_count);
    
    // Publish total sensor count as separate message
    String countPayload = String(gatewayID) + "," + String(sensor_count);
    // client.publish(mqtt_topic, countPayload.c_str());
    // clearAllData();
}
// 1101002609120099,bc:57:29:19:42:85,KBPro_605489,Active,-45,-45,-45,1,25.00,3030,36,36,16,16,1002,1002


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
/*
void simulateSensorData() {
  static int counter = 0;
  counter++;
  
  // Simulate sensor 1
  int x = -1024 + (counter % 200);
  int y = -1024 + (counter % 300);
  int z = -1024 + (counter % 400);
  updateSensor("AA:BB:CC:DD:EE:01", "Sensor1", -23 - (counter % 10), 25.0 + (counter % 5), 3010 - (counter % 50), x, y, z);
  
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
*/


//==============================================================
// Helper Functions for BLE Callback (with Flags)
//==============================================================

/**
 * Find and return pointer to service data in advertisement payload
 */
uint8_t* findServiceData(uint8_t* payload, uint8_t* payloadEnd, const uint8_t serviceUUID[3]) {
    while (payload < payloadEnd) {
        if (payload[1] == serviceUUID[0] && 
            payload[2] == serviceUUID[1] && 
            payload[3] == serviceUUID[2]) {
            return payload + 4;
        }
        payload += *payload + 1;
    }
    return nullptr;
}

/**
 * Process and print Eddystone TLM data
 */
void processTLMData(uint8_t* payload, BLEAdvertisedDevice& advertisedDevice) {
    Serial.println("\n\n*************************************** TLM Found");
    BLEEddystoneTLM eddystoneTLM;
    eddystoneTLM.setData(std::string((char *)payload, 14));

    Serial.printf("TLM battery voltage: %dmV\n", eddystoneTLM.getVolt());
    Serial.printf("TLM temperature: %.2f°C\n", eddystoneTLM.getTemp());
    Serial.printf("TLM advertise count: %d\n", eddystoneTLM.getCount());
    Serial.printf("TLM time since last reboot: %ds\n", eddystoneTLM.getTime());
}

/**
 * Process and print KBeacon data
 */
void processKBeaconData(uint8_t* payload, BLEAdvertisedDevice& advertisedDevice) {
    Serial.println("\n\n*************************************** KBeacon Found");
    BLEKBeacon kBeacon;
    kBeacon.setData(payload);

    Serial.print("KBeacon name: ");
    Serial.println(advertisedDevice.getName().c_str());
    Serial.print("KBeacon address: ");
    Serial.println(advertisedDevice.getAddress().toString().c_str());
    Serial.printf("KBeacon RSSI: %d \n", advertisedDevice.getRSSI());
    
    BLEUUID devUUID = advertisedDevice.getServiceUUID();
    Serial.print("KBeacon Service UUID: ");
    Serial.println(devUUID.toString().c_str());
    
    Serial.printf("KBeacon battery voltage: %dmV\n", kBeacon.getVoltage());
    Serial.printf("KBeacon temperature: %.2f°C\n", kBeacon.getTemperature());
    Serial.printf("KBeacon humidity: %.2f%%\n", kBeacon.getHumidity());
    Serial.printf("KBeacon acc x:%d, y:%d, z:%d\n", 
                  kBeacon.getAccelerometer_X(),
                  kBeacon.getAccelerometer_Y(), 
                  kBeacon.getAccelerometer_Z());


// void updateSensor(String mac, String name, int rssi, float temp, uint16_t batt, int16_t x, int16_t y, int16_t z)
// updateSensor("AA:BB:CC:DD:EE:01", "Sensor1", -23 - (counter % 10), 25.0 + (counter % 5), 3010 - (counter % 50), x, y, z);
    updateSensor(
      advertisedDevice.getAddress().toString().c_str(),
      advertisedDevice.getName().c_str(),
      advertisedDevice.getRSSI(),
      kBeacon.getTemperature(),
      kBeacon.getVoltage(),
      kBeacon.getAccelerometer_X(),
      kBeacon.getAccelerometer_Y(), 
      kBeacon.getAccelerometer_Z()
    );


}

/**
 * Process and print iBeacon data
 */
void processIBeaconData(BLEAdvertisedDevice& advertisedDevice) {
    std::string strManufacturerData = advertisedDevice.getManufacturerData();
    uint8_t cManufacturerData[100];
    strManufacturerData.copy((char *)cManufacturerData, strManufacturerData.length(), 0);

    if (strManufacturerData.length() == 25 && 
        cManufacturerData[0] == 0x4C && 
        cManufacturerData[1] == 0x00) {
        
        Serial.println("\n\n*************************************** iBeacon Found");
        BLEBeacon iBeacon = BLEBeacon();
        iBeacon.setData(strManufacturerData);

        Serial.print("iBeacon Device address: ");
        Serial.println(advertisedDevice.getAddress().toString().c_str());
        Serial.print("iBeacon Proximity UUID: ");
        Serial.println(iBeacon.getProximityUUID().toString().c_str());
        Serial.print("iBeacon Device Major: ");
        Serial.println(ENDIAN_CHANGE_U16(iBeacon.getMajor()));
        Serial.print("iBeacon Device Minor: ");
        Serial.println(ENDIAN_CHANGE_U16(iBeacon.getMinor()));
        Serial.print("iBeacon Device Measured power (RSSI at a 1m distance): ");
        Serial.println(iBeacon.getSignalPower());
    }
}

//==============================================================
// Main BLE Callback Class
//==============================================================

class MyAdvertisedDeviceCallbacks : public BLEAdvertisedDeviceCallbacks {
    
    void onResult(BLEAdvertisedDevice advertisedDevice) {
        // Check if this is a known sensor
        if (!isKnownSensor(&advertisedDevice)) return;

        // Get payload and search for service data
        uint8_t *payload = advertisedDevice.getPayload();
        const size_t payloadLen = advertisedDevice.getPayloadLength();
        uint8_t *payloadEnd = payload + payloadLen - 1;
        
        // Eddystone TLM & KBeacon BLE UUID: {length, 0xAA, 0xFE}
        const uint8_t serviceData_TLM_KBeacon[3] = {0x16, 0xAA, 0xFE};
        
        // Find the service data in the payload
        uint8_t* serviceDataPtr = findServiceData(payload, payloadEnd, serviceData_TLM_KBeacon);
        
        // Process service data if found
        if (serviceDataPtr != nullptr && serviceDataPtr < payloadEnd) {
            // Process Eddystone TLM
            if (USE_TLM && serviceDataPtr[0] == EDDYSTONE_TLM_FRAME_TYPE) {
                processTLMData(serviceDataPtr, advertisedDevice);
            }
            
            // Process KBeacon
            if (USE_KBeacon && serviceDataPtr[0] == KBEACON_FRAME_TYPE) {
                processKBeaconData(serviceDataPtr, advertisedDevice);
            }
        }

        // Process iBeacon from manufacturer data
        if (USE_iBeacon && advertisedDevice.haveManufacturerData()) {
            processIBeaconData(advertisedDevice);
        }
    }
};



void setup() {
  Serial.begin(115200);
  delay(1000);

  initKnownSensors();
  
  Serial.println("\n=== BLE Sensor Table Manager ===");
  Serial.println("Auto-deactivation timeout: 5 minutes");

  BLEDevice::init("");
  pBLEScan = BLEDevice::getScan(); // Create new scan
  pBLEScan->setAdvertisedDeviceCallbacks(new MyAdvertisedDeviceCallbacks());
  pBLEScan->setActiveScan(true); // Active scan uses more power, but gets results faster
  pBLEScan->setInterval(100);
  pBLEScan->setWindow(99); // Less or equal setInterval value
  
  // Initialize with sample data
  // updateSensor("AA:BB:CC:DD:EE:01", "Sensor1", -23, 25.0, 3010, -1024, -1024, -1024);
  // updateSensor("AA:BB:CC:DD:EE:02", "Sensor2", -22, 23.0, 2940, 100, 300, 500);
  
  printSensors();
  printSensorStats();

  connectWiFi();
  connectMQTT();
  
  Serial.println("✅ Device ready. Scanning...\n");

}

void loop() {
    // WiFi and MQTT maintenance
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi disconnected. Reconnecting...");
        connectWiFi();
    }
    
    if (!client.connected()) {
        connectMQTT();
    }
    
    client.loop();


    BLEScanResults foundDevices = pBLEScan->start(scanTime, false);
    Serial.print("Devices found: ");
    Serial.println(foundDevices.getCount());
    Serial.println("Scan done!");
    pBLEScan->clearResults();
    delay(1000);

    checkInactiveSensors();

  // // Simulate new BLE data every 3 seconds
  // delay(3000);
  
  // Serial.println("\n=== New Data Received ===");
  // simulateSensorData();
  
  // Check for inactive sensors (every loop)
  
  // Print updated table
  // printSensors();
  

  // Print processed table every 2 minutes (120 seconds)
  static unsigned long lastProcessedPrint = 0;
  unsigned long currentMillis = millis();

   // MQTT publish with interval
    static unsigned long lastMQTTPublish = 0;
    // unsigned long currentMillis = millis();
  
  // if (currentMillis - lastProcessedPrint >= PRINT_INTERVAL) {
  //   printProcessedTable();
  //   lastProcessedPrint = currentMillis;
  //   clearAllData();
  // }

    if (currentMillis - lastMQTTPublish >= MQTT_PUBLISH_INTERVAL) {
        if (sensor_count > 0) {
          // printSensors();
          // delay(10);
          // printProcessedTable();
          delay(10);
          // mqttPublish();
          publishSensorData();
        } else {
            Serial.println("No sensors to publish");
        }
        lastMQTTPublish = currentMillis;
        clearAllData();
    }


  // Example: Test clear function after some time
  static int loop_count = 0;
  loop_count++;
  
  // After 30 seconds, clear all data (example)
  // if (loop_count == 10) {  // 10 * 3 seconds = 30 seconds
  //   clearAllData();  // Uncomment to test clear function
  // }
}

