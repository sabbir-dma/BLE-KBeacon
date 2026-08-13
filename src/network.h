
#include "Config.h"
#include <WiFi.h>
#include <PubSubClient.h>



#include <WiFiClientSecure.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <DNSServer.h>
#include <Update.h>


// Better approach: Use dynamic vector for known sensors
#include <vector>
std::vector<String> knownSensorsList;



String firmwareUrl = "https://raw.githubusercontent.com/gmsabbirahamed/test/main/firmware/beacon.bin";


//====================================================
// WIFI
//====================================================
// const char* ssid = "DMA-Hardware";
const char* ssid = "DMA-Link3-2Gn";
const char* password = "dmabd987";

// const char* ssid = "D062Ecom_2.4G";
// const char* password = "8941153500073";


const char* gatewayID = "1101002609120002";
const char* version = "1.0.1";


//====================================================
// MQTT
//====================================================
const char* mqtt_server = "broker2.dma-bd.com";
const int mqtt_port = 1883;
const char* mqtt_user = "broker2";
const char* mqtt_pass = "Secret!@#$1234";

const char* mqtt_topic = "DMA/BEACON/CHILLER/RSSI";
const char* mqtt_cmd_topic = "DMA/BEACON/CMD/1101002609120002";
const char* mqtt_response_topic = "DMA/BEACON/RESP/1101002609120002";


WiFiClient espClient;
PubSubClient client(espClient);

bool startOTA(const String& url);
bool removeKnownSensor(String mac);
void saveKnownSensorsList();


bool addKnownSensor(String mac);
void clearAllData();
void mqttPublish();


void processCommand(String cmd) {
    cmd.trim();
    if (cmd.length() == 0) return;
    
    Serial.printf("Processing command: %s\n", cmd.c_str());
    
    int spaceIndex = cmd.indexOf(' ');
    String command = cmd;
    String params = "";
    
    if (spaceIndex > 0) {
        command = cmd.substring(0, spaceIndex);
        params = cmd.substring(spaceIndex + 1);
        params.trim();
    }
    
    String response = "";
    
    if (command == "reboot") {
        response = "REBOOT:OK";
        client.publish(mqtt_response_topic, response.c_str());
        delay(1000);
        ESP.restart();
        
    } else if (command == "set_config") {
        int start = 0;
        while (start < params.length()) {
            int end = params.indexOf(',', start);
            String pair = params.substring(start, end == -1 ? params.length() : end);
            pair.trim();
            
            int eqPos = pair.indexOf('=');
            if (eqPos > 0) {
                String key = pair.substring(0, eqPos);
                String value = pair.substring(eqPos + 1);
                key.trim();
                value.trim();
                
                if (key == "PUBLISH_INTERVAL") {
                    PRINT_INTERVAL = value.toInt();
                } else if (key == "DEACTIVATE_TIMEOUT") {
                    DEACTIVATE_TIMEOUT = value.toInt();
                } 
            }
            
            if (end == -1) break;
            start = end + 1;
        }
        
        response = "SET_CONFIG:OK";
        client.publish(mqtt_response_topic, response.c_str());
        Serial.println("✅ Configuration updated via MQTT");
        
    }
    else if (command == "get_config") {
        char configStr[256];
        snprintf(configStr, sizeof(configStr),
                "CONFIG: DEACTIVATE_TIMEOUT=%d,PUBLISH_INTERVAL=%d",
                DEACTIVATE_TIMEOUT, PRINT_INTERVAL);
        client.publish(mqtt_response_topic, configStr);
        
    }
    else if (command == "get_version") {
        client.publish(mqtt_response_topic, version);
    }
    else if (command == "clear_data") {
        clearAllData();
        client.publish(mqtt_response_topic, "clear all data");
    }
    else if (command == "data_req") {
        mqttPublish();
        client.publish(mqtt_response_topic, "clear all data");
    }
    else if (command == "add_beacon") {
        // Format: add_beacon bc:57:29:19:42:97
        // or add_beacon bc:57:29:19:42:97,SensorName (optional name)
        String mac = params;
        String name = "";
        
        int commaIndex = params.indexOf(',');
        if (commaIndex > 0) {
            mac = params.substring(0, commaIndex);
            name = params.substring(commaIndex + 1);
            name.trim();
        }
        
        mac.trim();
        mac.toLowerCase();
        
        if (mac.length() == 17) { // Basic MAC validation (xx:xx:xx:xx:xx:xx)
            if (addKnownSensor(mac)) {
                response = "ADD_BEACON:OK," + mac;
                if (name.length() > 0) {
                    response += "," + name;
                    // Note: Currently we only store MAC, name is for display
                    // You can extend this to store name in Preferences too
                }
            } else {
                response = "ADD_BEACON:FAIL,already_exists";
            }
        } else {
            response = "ADD_BEACON:FAIL,invalid_mac_format";
        }
        
        client.publish(mqtt_response_topic, response.c_str());
        
    } else if (command == "remove_beacon") {
        // Format: remove_beacon bc:57:29:19:42:97
        String mac = params;
        mac.trim();
        mac.toLowerCase();
        
        if (removeKnownSensor(mac)) {
            response = "REMOVE_BEACON:OK," + mac;
        } else {
            response = "REMOVE_BEACON:FAIL,not_found";
        }
        
        client.publish(mqtt_response_topic, response.c_str());
        
    } else if (command == "list_beacons") {
        String list = "LIST_BEACONS:";
        for (size_t i = 0; i < knownSensorsList.size(); i++) {
            if (i > 0) list += ",";
            list += knownSensorsList[i];
        }
        client.publish(mqtt_response_topic, list.c_str());
        
    } else if (command == "clear_beacons") {
        // Clear all known sensors
        knownSensorsList.clear();
        saveKnownSensorsList();
        response = "CLEAR_BEACONS:OK";
        client.publish(mqtt_response_topic, response.c_str());
        Serial.println("✅ All beacons cleared");
        
    } else if (command == "help") {
        String help = "HELP: Commands:\n";
        help += "  reboot\n";
        help += "  set_config key1=value1,key2=value2,...\n";
        help += "  get_config\n";
        help += "  add_beacon mac,[name]\n";
        help += "  remove_beacon mac\n";
        help += "  list_beacons\n";
        help += "  clear_beacons\n";
        help += "  help\n";
        help += "Config keys: PUBLISH_INTERVAL, DEACTIVATE_TIMEOUT";
        client.publish(mqtt_response_topic, help.c_str());
        
    }
    
    else if (command == "ota") {
            startOTA(firmwareUrl);
        } else if (command.startsWith("http://") || command.startsWith("https://")) {
            firmwareUrl = command;
            startOTA(firmwareUrl);
        } else if (command.startsWith("ota ")) {
            String link = command.substring(4);
            link.trim();
            if (link.startsWith("http://") || link.startsWith("https://")) {
                firmwareUrl = link;
                startOTA(firmwareUrl);
            }
        }
    
    else {
        response = "ERROR: Unknown command: " + command;
        client.publish(mqtt_response_topic, response.c_str());
    }
}



// MQTT Callback
void mqttCallback(char* topic, byte* payload, unsigned int length) {
    String message = "";
    for (unsigned int i = 0; i < length; i++) {
        message += (char)payload[i];
    }
    
    Serial.printf("\n📥 Command Received on [%s]: %s\n", topic, message.c_str());
    processCommand(message);
}


// WiFi Connection
void connectWiFi() {
    if (WiFi.status() == WL_CONNECTED) return;
    
    Serial.printf("Connecting to WiFi : %s\n", ssid);
    WiFi.mode(WIFI_STA);
    WiFi.begin(ssid, password);
    
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
        if (millis() - start > 20000) {
            Serial.println("\nWiFi timeout!");
            WiFi.disconnect(true);
            delay(1000);
            WiFi.begin(ssid, password);
            start = millis();
        }
    }
    
    Serial.println();
    Serial.println("WiFi Connected");
    Serial.print("IP : ");
    Serial.println(WiFi.localIP());
}

// MQTT Connection
void connectMQTT() {
    client.setServer(mqtt_server, mqtt_port);
    client.setCallback(mqttCallback);
    
    while (!client.connected()) {
        Serial.print("Connecting MQTT... ");
        String clientID = "ESP32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
        
        if (client.connect(clientID.c_str(), mqtt_user, mqtt_pass)) {
            Serial.println("Connected");
            if (client.subscribe(mqtt_cmd_topic)) {
                Serial.printf("Subscribed to: %s\n", mqtt_cmd_topic);
            }
        } else {
            Serial.printf("Failed (%d). Retry in 3 sec...\n", client.state());
            delay(3000);
        }
    }
}



bool startOTA(const String& url) {
    WiFiClientSecure client;
    client.setInsecure();

    HTTPClient http;
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);

    if (!http.begin(client, url)) {
        Serial.println("HTTP begin failed");
        return false;
    }

    int httpCode = http.GET();
    if (httpCode != HTTP_CODE_OK) {
        Serial.printf("HTTP error: %d\n", httpCode);
        http.end();
        return false;
    }

    int totalSize = http.getSize();
    WiFiClient* stream = http.getStreamPtr();

    if (!Update.begin(totalSize > 0 ? totalSize : UPDATE_SIZE_UNKNOWN)) {
        Serial.printf("Update begin failed: %s\n", Update.errorString());
        http.end();
        return false;
    }

    size_t written = 0;
    uint8_t buffer[1024];
    int lastPercent = -1;

    while (http.connected() && (totalSize < 0 || written < totalSize)) {
        size_t available = stream->available();
        if (available) {
            int readLen = stream->readBytes(buffer, min(available, sizeof(buffer)));
            Update.write(buffer, readLen);
            written += readLen;

            if (totalSize > 0) {
                int percent = (written * 100) / totalSize;
                if (percent != lastPercent) {
                    Serial.print("\rOTA [");
                    int barWidth = 30;
                    int filled = (percent * barWidth) / 100;
                    for (int i = 0; i < barWidth; i++) {
                        Serial.print(i < filled ? "#" : " ");
                    }
                    Serial.printf("] %3d%%", percent);
                    lastPercent = percent;
                }
            }
        }
        delay(1);
    }

    if (!Update.end()) {
        Serial.printf("\nUpdate error: %s\n", Update.errorString());
        http.end();
        return false;
    }

    if (!Update.isFinished()) {
        Serial.println("\nUpdate not finished");
        http.end();
        return false;
    }

    http.end();
    ESP.restart();
    return true;
}


