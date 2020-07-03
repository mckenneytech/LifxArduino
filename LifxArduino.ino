/*
 * Controls a NeoPixel strip from the LIFX app, using an ESP8266.
 *
 * Adapted from LifxZoneStrip by VinzzB (https://github.com/VinzzB/LifxZoneStrip),
 * which targets an Arduino with wired Ethernet and APA102 LEDs. Changed in 2020
 * to run on an ESP8266 over WiFi with NeoPixels.
 *
 * Licensed under the GNU GPL v3, like the original. See LICENSE.
 */

#include <ESP8266WiFi.h>
#include <WiFiUdp.h>
#include <Adafruit_NeoPixel.h>
#include <EEPROM.h>

#include "color.h"
#include "lifx.h"

// LED settings (NeoPixel specific)
const uint16_t led_count = 300; // Total LEDs in the strip
const int led_pin = 14; // Arduino pin to output the strip
Adafruit_NeoPixel strip(led_count, led_pin, NEO_GRB + NEO_KHZ800); // NeoPixel data structure

// Zone settings (Z light specific)
const uint8_t zone_count = 32; // Number of zones in the Lifx Z-light device
const uint8_t leds_per_zone[zone_count] = {9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10};  // Number of LEDS in each zones, assume these add up to led_count
HSBK zone_colors[zone_count]; // Color of each led using HSBK format
							// HSBK is the Lifx color system - Hue, Saturation, Brightness, Kelvin
// Vars for Lifx-Z effects
unsigned long last_move_effect_time;
uint32_t move_speed = 0; // How fast the zones should rotate
uint8_t  move_direction; // On for positive and off for negative
uint16_t move_start_led = 0; // Where to start counting each zone, this shifts down the strip on each movement

// Network settings (Lifx/Wifi specific)
WiFiUDP Udp;
const char *ssid = "YOUR_WIFI_SSID";
const char *password = "YOUR_WIFI_PASSWORD";
unsigned char mac[6];
lifxEeprom eeprom;										   //holds vars for label, location, group.
uint16_t power_status = 0;								   //0 | 65535
uint8_t site_mac[] = {0x4c, 0x49, 0x46, 0x58, 0x56, 0x32}; // spells out "LIFXV2" - version 2 of the app changes the site address to this...

// First we need to set up WiFi and initialize the LED strip
void setup()
{
	Serial.begin(115200);

	// Connect to WiFi
	Serial.println();
	Serial.println();
	Serial.print("Connecting to ");
	Serial.println(ssid);

	WiFi.begin(ssid, password);

	while (WiFi.status() != WL_CONNECTED)
	{
		delay(500);
		Serial.print(".");
	}

	Serial.println("");
	Serial.println("WiFi connected!");
	Serial.print("IP address: ");
	Serial.println(WiFi.localIP());
	WiFi.macAddress().getBytes(mac, 6);
	Serial.print("Mac address: ");
	Serial.println(WiFi.macAddress());

	readEEPROM();
	char tempvals[136] = {
		0x41, 0x72, 0x64, 0x75, 0x69, 0x6e, 0x6f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x90, 0xE5, 0xFE, 0x3F, 0x78, 0xE7, 0xFE, 
		0x3F, 0xD0, 0xDA, 0xFF, 0x3F, 0x20, 0x00, 0x00, 0x00, 0x8F, 0x15, 0xBF, 0x6E, 0x97, 0x0F, 0xF2, 0xC2, 0xD2, 0xC7, 0x02, 0xC5, 0x48, 0xDA, 
		0x45, 0x04, 0x41, 0x70, 0x61, 0x72, 0x74, 0x6D, 0x65, 0x6E, 0x74, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xB2, 0x8F, 0x8F, 0xB7, 0x98, 0xF1, 0xA8, 0xD9, 0x64, 0x81, 0x0D, 0xF3, 
		0xD4, 0x91, 0xAA, 0x1A, 0x4F, 0x66, 0x66, 0x69, 0x63, 0x65, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
  	};
	for(int i = 0; i < 136; i++)
	{
		eeprom.raw[i] = tempvals[i];
		Serial.print(eeprom.raw[i], HEX);
		Serial.print(" ");
	}
	Serial.println();
	Serial.print("Label: ");
	Serial.println(eeprom.label);
	Serial.print("Location: ");
	printLocOrGroup(eeprom.location);
	Serial.println();      
	Serial.print("Group: ");
	printLocOrGroup(eeprom.group);
	Serial.println(" ");

	// Initialize the strip
	HSBK startingColor;
	strip.begin();	// Initialize NeoPixel strip
	startingColor.hue = 0;
	startingColor.sat = 0;
	startingColor.bri = 33930;	// Half brightness
	startingColor.kel = 2500;	// Lifx setting called 'ultra warm'
	for(int i = 0; i < zone_count; i++) zone_colors[i] = startingColor; // Set all LEDs to the default
	power_status = 65535;	// Set the status to 'on'
	setZones();	// Turn the strip on with the settings we just created

	Udp.begin(LifxPort);
}

// On each loop we should adjust the move effect if needed, then check for new requests
void loop()
{
	LifxPacket request;

	// If the light is on and moving and it's time to change it, then adjust move_start_led to set new zone colors
	if(move_speed > 0 && power_status > 0 && millis() - last_move_effect_time >= (move_speed / led_count )) 
	{
		// Reset the timer
		last_move_effect_time = millis();

		// If move_direction, then add one otherwise subtract one, mod by led_count to wrap to each end of the strip
		move_start_led = (move_direction ? move_start_led + 1 : move_start_led - 1) % led_count;
		
		// Adjust the zones based on movement
		setZones(); 
	}

	// If there's UDP data available, handle that
	uint16_t packetSize = Udp.parsePacket();
	if (packetSize >= LifxPacketSize)
	{
		//read first 36 bytes.
		Udp.read((char *)request.raw, LifxPacketSize);
		request.data_size = packetSize - LifxPacketSize;

		handleRequest(request);
	}
}

// Adjust the strip based on each zone movement
// Starting from move_start_led, set each zone to the correct color
void setZones() 
{
	if (power_status)
	{
		uint16_t currentLED = move_start_led;
		
		// Loop over each zone
		for(int currentZone = 0; currentZone < zone_count; currentZone++)
		{
			// Find the index of the last LED in the current zone
			uint8_t endOfZone = currentLED + leds_per_zone[currentZone];
			// Loop over every LED in that zone
			for(currentLED; currentLED < endOfZone; currentLED++)
			{
				// Set the desired color to the current zone color
				uint32_t ledColor = hsbk2rgb(zone_colors[currentZone]);
				strip.setPixelColor(currentLED, ledColor);
			}
		}
	} else { // Power is off, so strip should be off
		for(int i = 0; i < led_count; i++)
		{
			uint32_t ledColor = strip.Color(0, 0, 0);
			strip.setPixelColor(i, ledColor);
		}
	}
	strip.show();
}

void printLocOrGroup(char data[])
{
	for(char x = 16; x < LifxLocOrGroupSize; x++)
		Serial.write(data[x]);  
}

char eeprom_check[] = { 'L','I','F','X' };

void readEEPROM() 
{
	Serial.println("Restoring bulb settings from EEPROM..:");
	//read 136 bytes from eeprom and push into eeprom struct. (offset 4)     
	//for(uint8_t x = 0; x < 140; x++) 
	//{
	//	uint8_t b = EEPROM.read(x);
	//	if(x > 3) //push every byte beyond position 3 in struct
	//		eeprom.raw[x-4] = b;
	//	else if(b != eeprom_check[x]) //the first 4 bytes must spell LIFX
	//	{
	//		Serial.println("EEPROM does not contain LIFX settings.");
	//		break; //if not, exit the loop.
	//	}
	//}

	Serial.print("Label: ");
	Serial.println(eeprom.label);
	Serial.print("Location: ");
	printLocOrGroup(eeprom.location);
	Serial.println();      
	Serial.print("Group: ");
	printLocOrGroup(eeprom.group);
	Serial.println();
}

void writeEEPROM() 
{
	Serial.print("Writing settings to EEPROM...");
	//for(uint8_t x = 0; x < 4; x++)
	//	EEPROM.put(x, eeprom_check[x]);
	//for(uint8_t x = 4; x < 140; x++) 
	//	EEPROM.put(x, eeprom.raw[x-4]);
	//Serial.println("Done!");

	Serial.print("eeprom: ");
	for(int i = 0; i < 136; i++)
	{
		Serial.print(eeprom.raw[i], HEX);
		Serial.print(" ");
	}
	Serial.println();
}

void handleRequest(LifxPacket &request)
{
	uint16_t i = 0;		 //global iterator used in this method for various stuff.
	LifxPacket response; //first 36 bytes;
	response.source = request.source;
	response.sequence = request.sequence;
	//get lifx payload.
	const unsigned long length = request.type == SET_EXTENDED_COLOR_ZONES ? 8 : request.data_size;
	uint8_t *reqData = new uint8_t[length];
	Udp.read((char *)reqData, length);
	uint8_t responseData[LifxMaximumPacketSize - LifxPacketSize]; //Lifx Payload for response
	Serial.print("IN ");
	printLifxPacket(request, reqData);

	switch (request.type)
	{
		case /* 0x75 (117) */ SET_POWER_STATE:
		{
			power_status = word(reqData[1], reqData[0]); // 0 | 65535
			setZones();
		}
		case /* 0x74 (116) */ GET_POWER_STATE:
		{
			writeUInt(responseData, 0, power_status);
			return prepareAndSendPacket(request, response, POWER_STATE, responseData, 2); //0x76 (118)
		}
		case /* 0x66 (102) */ SET_LIGHT_STATE:
		{
			for(int i = 0; i < zone_count; i++)
				memcpy(&zone_colors[i], reqData + 1, 8);
			setZones();
		}
		case /* 0x65 (101) */ GET_LIGHT_STATE:
		{
			sendLightStateResponse(request, response, responseData);
			break;
		}
		case /* 0x1FC (508) */ SET_MULTIZONE_EFFECT: 
		{
			uint8_t move_enable = reqData[4];
			if(move_enable) {
				move_direction = reqData[31]; //effect.parameters[1];
				memcpy(&move_speed,reqData + 7,4);       
			} else {
				move_speed = 0;
				move_start_led = 0;
			}
		}
		case /* 0x1FB (507) */ GET_MULTIZONE_EFFECT:
		{
			for(i = 0; i < 60; i++) 
				responseData[i] = NULL_BYTE;
			
			responseData[4] = 0;
			memcpy(responseData + 7, (void *) &move_speed, 4);
			responseData[31] = 0;
			return prepareAndSendPacket(request, response, STATE_MULTIZONE_EFFECT, responseData, 59); //0x1FD (509)
		}
		case /* 0x31 (49) */ SET_LOCATION:
		{
			memcpy(eeprom.location, reqData, LifxLocOrGroupSize);
			memcpy(&eeprom.grp_loc_updated_at, reqData + 48, 8);
			writeEEPROM();

		}
		case /* 0x30 (48) */ GET_LOCATION:
		{
			memcpy(responseData, eeprom.location, LifxLocOrGroupSize);
			memcpy(responseData + 48, &eeprom.grp_loc_updated_at, 8);
			return prepareAndSendPacket(request, response, STATE_LOCATION, responseData, 56); //0x32 (50)
		}
		case /* 0x33 (51) */ SET_GROUP:
		{
			memcpy(eeprom.group, reqData, LifxLocOrGroupSize);
			memcpy(&eeprom.grp_loc_updated_at, reqData + 48, 8);
			writeEEPROM();
		}
		case /* 0x34 (52) */ GET_GROUP:
		{
			memcpy(responseData, eeprom.group, LifxLocOrGroupSize);
			memcpy(responseData + 48, &eeprom.grp_loc_updated_at, 8);
			return prepareAndSendPacket(request, response, STATE_GROUP, responseData, 56); //0x35 (53)
		}
		case /* 0x18 (24) */ SET_BULB_LABEL:
		{
			memcpy(&eeprom.label, &reqData, LifxBulbLabelLength);
			writeEEPROM();
		}
		case /* 0x17 (23) */ GET_BULB_LABEL:
		{
			return prepareAndSendPacket(request, response, BULB_LABEL, (uint8_t *) eeprom.label, sizeof(eeprom.label)); //0x19 RSP 25
		}
		case /* 0x0e (14) */ GET_MESH_FIRMWARE_STATE:
		case /* 0x12 (18) */ GET_WIFI_FIRMWARE_STATE:
		{
			return prepareAndSendPacket(request, response,
										request.type == GET_WIFI_FIRMWARE_STATE ? WIFI_FIRMWARE_STATE : MESH_FIRMWARE_STATE,
										FirmwareVersionData, 20);
		}
		case /* 0x20 (32) */ GET_VERSION_STATE:
		{
			// respond to get command
			writeUInt(responseData, 0, LifxBulbVendor);
			writeUInt(responseData, 2, NULL_BYTE);
			writeUInt(responseData, 4, LifxBulbProduct);
			writeUInt(responseData, 6, NULL_BYTE);
			writeUInt(responseData, 8, LifxBulbVersion);
			writeUInt(responseData, 10, NULL_BYTE);
			return prepareAndSendPacket(request, response, VERSION_STATE, responseData, 12); //0x21  (33)
		}
		case /* 0x02 (2) */ GET_PAN_GATEWAY:
		{
			responseData[0] = SERVICE_UDP;
			writeUInt(responseData, 1, LifxPort);
			writeUInt(responseData, 3, NULL_BYTE);
			return prepareAndSendPacket(request, response, PAN_GATEWAY, responseData, 5); //0x03 (3)
		}
		case /* 0x10 (16) */ GET_WIFI_INFO:
		{
			//write float signal (4bytes)
			writeUInt(responseData, 0, 0x3F7D); //0.99
			writeUInt(responseData, 2, 0x70A4); //0.99
			for (i = 4; i < 12; i++)
				responseData[i] = NULL_BYTE;
			//write short mcu_temp (2bytes)
			writeUInt(responseData, 12, 20);
			return prepareAndSendPacket(request, response, STATE_WIFI_INFO, responseData, 14); // 0x11 (17)
		}
		case /* 510 */ SET_EXTENDED_COLOR_ZONES: 
		{
			uint16_t index = word(reqData[6], reqData[5]);
			//get each HSBK value as stream and put it in the appropriate zone.
			for(i = 0;i< reqData[7] ;i++)
				Udp.read((char *) zone_colors[index + i].raw, 8);          
			setZones(); 
			if(request.ack_required)
				return prepareAndSendPacket(request, response, LIFX_ACK, responseData, 0);      
			if(!request.res_required)
				break;      
		}   
		case /* 511 */ GET_EXTENDED_COLOR_ZONES: 
		{
			prepareResponse(response, STATE_EXTENDED_COLOR_ZONES, 5 + (8 * zone_count));
			writeUInt(responseData,0,zone_count);
			writeUInt(responseData,2,0); //index
			responseData[4] = zone_count; //colors_count
			sendPacket(response, responseData, 5 , false);
			//stream each hsbk zone value to client.
			for(i = 0; i < zone_count; i++)
				Udp.write(zone_colors[i].raw, 8);
			Udp.endPacket();
			break;
		} 
		case /* 0x36  */ 54:
		{
			//Unknown packet type. It has something to do with the Lifx cloud.Client asks bulb if it is attached to the cloud or not?
			//Responding with packet type 56 and 16 bytes as data stops the broadcast madness...
			for (i = 0; i < 16; i++)
				responseData[i] = NULL_BYTE;
			return prepareAndSendPacket(request, response, 56, responseData, 16);
		}
		case 701:
		{
			//Responding with an empty 702 packet keeps the client happy.
			return prepareAndSendPacket(request, response, 702, responseData, 0);
		}
	};

}

uint32_t hsbk2rgb(HSBK color)
{
	uint16_t hue = map(color.hue, 0, 65535, 0, 360);
	uint16_t sat = map(color.sat, 0, 65535, 0, 255);
	uint16_t bri = map(color.bri, 0, 65535, 0, 255);

	// Kelvin is set when using a white color
	if(color.kel > 0 && sat < 1)
	{
		rgb kelvin_rbg = kelvinToRGB(color.kel);
		hsv kelvin_hsv = rgb2hsv(kelvin_rbg);

		// Set new values for bulb
		hue = kelvin_hsv.h;
		sat = map(kelvin_hsv.s*1000, 0, 1000, 0, 255);
	}
	uint8_t finalrgb[] = {0, 0, 0};
	hsb2rgb(hue, sat, bri, finalrgb);
	return strip.Color(finalrgb[0], finalrgb[1], finalrgb[2]);
}

/*
Convert a HSB color to RGB
@param h The hue (0..65535) (Will be % 360)
@param s The saturation value (0..255)
@param b The brightness (0..255)
*/
void hsb2rgb(uint16_t hue, uint8_t sat, uint8_t val, uint8_t rgb[])
{
	uint8_t setColorIdx[] {1, 0, 2};
	hue %= 360;
	rgb[0] = rgb[1] = rgb[2] = val;
	if(sat)
	{
		uint8_t base = ((255 - sat) * val) >> 8;
		uint8_t slice = hue / 60;
		rgb[slice < 2 ? 2 : slice < 4 ? 0 : 1] = base;
		rgb[setColorIdx[slice % 3]] = (((val - base) * (!slice ? hue : (slice % 2 ? (60 - (hue % 60)) : (hue % 60)))) / 60 ) + base;
	}
}

void prepareAndSendPacket(LifxPacket &request, LifxPacket &response, uint16_t packet_type, uint8_t responseData[], uint16_t data_size)
{
	prepareResponse(response,
					request.ack_required ? LIFX_ACK : packet_type,
					request.ack_required ? 0 : data_size);
	sendPacket(response, responseData);
}

void prepareResponse(LifxPacket &response, uint16_t packet_type, uint16_t data_size)
{
	response.res_required = response.ack_required = false;
	response.type = packet_type;
	response.protocol = 1024;
	response.reserved2 = NULL_BYTE;
	response.addressable = true;
	memcpy(response.target, mac, 6);
	response.target[7] = response.target[6] = NULL_BYTE;
	memcpy(response.reserved1, site_mac, 6);
	response.data_size = data_size;						 //NOT included in response
	response.size = response.data_size + LifxPacketSize; //included in response!
}

void sendPacket(LifxPacket &pkt, uint8_t responseData[])
{
	sendPacket(pkt, responseData, pkt.data_size, true);
}

void sendPacket(LifxPacket &pkt, uint8_t responseData[], uint16_t data_size, bool finishPacket)
{
	Udp.beginPacket(Udp.remoteIP(), Udp.remotePort()); //startUdpSendPacket():
													   // Udp.beginPacket(broadcastIp, LifxPort); //BROADCASTS (test sync to multiple clients)
	Udp.write(pkt.raw, LifxPacketSize);
	Udp.write(responseData, data_size);
	if (finishPacket)
		Udp.endPacket();
	Serial.print("OUT ");
	printLifxPacket(pkt, responseData);
}

void sendLightStateResponse(LifxPacket &request, LifxPacket &response, uint8_t responseData[])
{
	memcpy(responseData, zone_colors[0].raw, 8);
	writeUInt(responseData, 8, NULL_BYTE);
	writeUInt(responseData, 10, power_status);
	uint8_t i = 0;
	// label
	for (i = 0; i < 32; i++)
	{
		responseData[12 + i] = lowByte(eeprom.label[i]);
	}
	//tags (reserved)
	for (i = 0; i < 8; i++)
	{
		responseData[44 + i] = NULL_BYTE;
	}
	prepareAndSendPacket(request, response, LIGHT_STATUS, responseData, 52);
}

void writeUInt(uint8_t data[], uint8_t offset, uint16_t value)
{
	data[offset] = value;
	data[offset + 1] = value >> 8;
}

void printLifxPacket(LifxPacket &request, uint8_t reqData[])
{
	uint8_t i = 0;

	Serial.print(Udp.remoteIP()); //todo: broadcast or unicast...
	Serial.print(":");
	Serial.print(Udp.remotePort()); //todo: will change when implementing decent broadcasts

	Serial.print(" Size:");
	Serial.print(request.size);

	Serial.print(" | source: 0x");
	Serial.print(request.source, HEX);

	Serial.print(" | target: 0x");
	for (i = 0; i < 8; i++)
	{
		Serial.print(request.target[i], HEX);
		Serial.print(" ");
	}

	//    Serial.print(F(" | reserved1: 0x"));
	//    for(i = 0; i < 6; i++) {
	//      Serial.print(request.reserved1[i], HEX);
	//      Serial.print(F(" "));
	//    }

	Serial.print(" | res_required:");
	Serial.print(request.res_required);

	Serial.print(" | ack_required:");
	Serial.print(request.ack_required);

	//    Serial.print(F(" | reserved2: 0x"));
	//    Serial.print(request.reserved2, HEX);

	Serial.print(" | sequence: 0x");
	Serial.print(request.sequence, HEX);

	//    Serial.print(F(" | reserved3: 0x"));
	//    Serial.print(request2.reserved3, HEX);

	Serial.print(" | type: 0x");
	Serial.print(request.type, HEX);
	Serial.print(" (");
	Serial.print(request.type);
	Serial.print(")");

	//    Serial.print(F(" | reserved4: 0x"));
	//    Serial.print(request.reserved4, HEX);

	Serial.print(" | data: ");
	if (request.type == 510 || request.type == 512)
		Serial.print("< Stream >");
	else
	{
		for (i = 0; i < request.data_size; i++)
		{
			Serial.print(reqData[i], HEX);
			Serial.print(" ");
		}
	}

	//    Serial.print(F(" | data_size:"));
	//    Serial.print(request.data_size);
	Serial.println();
}
