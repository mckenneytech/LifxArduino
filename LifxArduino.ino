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

#include "color.h"
#include "lifx.h"

const char *ssid = "YOUR_WIFI_SSID";
const char *password = "YOUR_WIFI_PASSWORD";

// LED settings
const uint16_t led_count = 7;
const int led_pin = 14;
Adafruit_NeoPixel jewel(led_count, led_pin, NEO_GRB + NEO_KHZ800);
HSBK led_colors[led_count];

// Lifx bulb settings
WiFiUDP Udp;
unsigned char mac[6];
lifxEeprom eeprom;										   //holds vars for label, location, group.
uint16_t power_status = 0;								   //0 | 65535
uint8_t site_mac[] = {0x4c, 0x49, 0x46, 0x58, 0x56, 0x32}; // spells out "LIFXV2" - version 2 of the app changes the site address to this...

//vars for Lifx-Z effects. currently only 'move'.
unsigned long last_move_effect_time;
uint32_t move_speed;
uint8_t  move_direction;
uint16_t move_start_led = 0;

void setup()
{
	Serial.begin(115200);
	while (!Serial)
	{
		; /* wait for serial port to connect. Needed for native USB port only*/
	}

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

	jewel.begin();
	for (int i = 0; i < led_count; i++)
	{
		jewel.setPixelColor(i, 255, 255, 255);
	}
	jewel.show();
	power_status = 65535;

	Udp.begin(LifxPort);
}

void loop()
{
	LifxPacket request;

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

void handleRequest(LifxPacket &request)
{
	uint16_t i = 0;		 //global iterator used in this method for various stuff.
	LifxPacket response; //first 36 bytes;
	response.source = request.source;
	response.sequence = request.sequence;
	//get lifx payload.
	const size_t length = request.type == SET_EXTENDED_COLOR_ZONES ? 8 : request.data_size;
	uint8_t *reqData = new uint8_t[length];
	Udp.read((char *)reqData, request.type == SET_EXTENDED_COLOR_ZONES ? 8 : request.data_size);
	uint8_t responseData[LifxMaximumPacketSize - LifxPacketSize]; //Lifx Payload for response
	Serial.print("IN ");
	printLifxPacket(request, reqData);

	switch (request.type)
	{
		case /* 0x75 (117) */ SET_POWER_STATE:
		{
			power_status = word(reqData[1], reqData[0]); // 0 | 65535
			for (int i = 0; i < led_count; i++)
			{
				uint32_t ledColor = power_status ? hsbk2rgb(led_colors[i]) : jewel.Color(0, 0, 0);
				jewel.setPixelColor(i, ledColor);
			}
			jewel.show();
		}
		case /* 0x74 (116) */ GET_POWER_STATE:
		{
			writeUInt(responseData, 0, power_status);
			return prepareAndSendPacket(request, response, POWER_STATE, responseData, 2); //0x76 (118)
		}
		case /* 0x66 (102) */ SET_LIGHT_STATE:
		{
			for(int i = 0; i < led_count; i++)
			{
				memcpy(&led_colors[i], reqData + 1, 8);
				uint32_t ledColor = power_status ? hsbk2rgb(led_colors[i]) : jewel.Color(0, 0, 0);
				jewel.setPixelColor(i, ledColor);
			}
			jewel.show();

		}
		case /* 0x65 (101) */ GET_LIGHT_STATE:
		{
			sendLightStateResponse(request, response, responseData);
			break;
		}
		case /* 0x31 (49) */ SET_LOCATION:
		{
			//Serial.print("Location setting to ");
			//Serial.println((char *) reqData);
			memcpy(eeprom.location, reqData, LifxLocOrGroupSize);
			memcpy(&eeprom.grp_loc_updated_at, reqData + 48, 8);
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
	return jewel.Color(finalrgb[0], finalrgb[1], finalrgb[2]);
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
	memcpy(responseData, led_colors[0].raw, 8);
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
