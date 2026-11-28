#include "Control.hpp"
#include "Network.hpp"

#include "Stone_HMI_Define.h"

#include "private.hpp"

Control * Control::control = nullptr;

Control * Control::getInstance() {
	if(control == nullptr) {
		control = new Control();
	}

	return control;
}

void Control::beginSerialPort(HardwareSerial& serial, unsigned long baud, uint32_t config, int8_t rxPin, int8_t txPin) {
	serial.setRxBufferSize(APPLICATION_SERIAL_BUFFER_SIZE);
	serial.begin(baud, config, rxPin, txPin);
	serial.onReceive([&]() {
		static unsigned char buffer[APPLICATION_SERIAL_BUFFER_SIZE] = {0};
		static unsigned int bufferCharPosition = 0;
		static unsigned char c;

		while (serial.available() > 0) {
			c = (unsigned char) serial.read();
			buffer[bufferCharPosition] = c; // append each character
			bufferCharPosition++; // next character position

			// process and reset if buffer is full
			if (bufferCharPosition >= APPLICATION_SERIAL_BUFFER_SIZE) {
				if (Uart_HMI_Data_Analysis(buffer, bufferCharPosition)) {
					this->processMessage(nullptr, (size_t) 0, false);
				}
			}
		}

		// process data ramaining
		if (bufferCharPosition > 0) {
			if (Uart_HMI_Data_Analysis(buffer, bufferCharPosition)) {
				this->processMessage(nullptr, (size_t) 0, false);
			}
		}
		bufferCharPosition = 0;
	});
}

void Control::processMessage(unsigned char * message, size_t length, bool printable) {
	Serial.printf("CMD: %04X\n", hmi_msg.cmd);

	Serial.print("data: ");
	for (uint16_t i = 0; i < hmi_msg.len; i++) { // print payload
		Serial.print((char) hmi_msg.data[i]);
	}

	switch(hmi_msg.cmd) {
		case HMI_CMD_ACK_SYS_BOOT_CMD: // Display has booted
			return;

		case HMI_CMD_ACK_BUTTON_SYS:
		case HMI_CMD_ACK_BUTTON_USER:
			if (strncmp("btn_config",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("configPage");
				return;
			}
			if (strncmp("btn_plotter",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("home_page");
				return;
			}
			if (strncmp("btn_history",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("historyPage");
				return;
			}
			if (strncmp("btn_credit",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("creditPage");
				return;
			}
			if (strncmp("btn_admin",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("sslPage");
				return;
			}
			if (strncmp("btn_start",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				static_cast<Surfer*>(this->modulesPointer[0])->handlePush(1);
				return;
			}
			if (strncmp("btn_stop", (const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				static_cast<Surfer*>(this->modulesPointer[0])->handlePush(0);
				return;
			}
			return;
	}
}

Control::Control() : messagesQueue(25), gloogerQueue(200), view(HOME) {
	unsigned int rollIndex = (sizeof(this->rolls) / sizeof(*this->rolls));
	char strRoll[5];
	while(rollIndex--) {
		sprintf(strRoll, "roll%d", rollIndex);
		this->rolls[rollIndex].preferences.begin(strRoll, false);
		this->rolls[rollIndex].maxSpinsQuantity = this->rolls[rollIndex].preferences.getUInt("spins", 0);
		this->rolls[rollIndex].name = this->rolls[rollIndex].preferences.getString("name", strRoll);
	}

	this->preferences.begin("global", false);

	Network::SSID = this->preferences.getString("netSsid", PRIVATE_NETWORK_SSID);
	Network::PASSWORD = this->preferences.getString("netPassword", PRIVATE_NETWORK_PASSWORD);

	Network::getInstance()->connect();
}

void Control::setRollQuantity(unsigned int typeIndex, unsigned int position, unsigned int newValue) {
	unsigned int quantity = this->rolls[typeIndex].maxSpinsQuantity;

	// Separate digits
	unsigned int digits[4];
	digits[0] = quantity % 10;
	digits[1] = (quantity / 10) % 10;
	digits[2] = (quantity / 100) % 10;
	digits[3] = (quantity / 1000) % 10;

	digits[position] = newValue;
	newValue = 0; // Clean to reusing below
	position = 1; // Clean to reusing below

	// thousandsDigit * 1000 + hundredsDigit * 100 + tensDigit * 10 + unitsDigit
	for(unsigned int i = 0; i < 4; ++i) {
		newValue += digits[i] * position;
		position *= 10;
	}

	this->rolls[typeIndex].maxSpinsQuantity = newValue;
	this->rolls[typeIndex].preferences.putUInt("spins", newValue);
}

unsigned int Control::getRollQuantity(unsigned int typeIndex) const {
	return this->rolls[typeIndex].maxSpinsQuantity;
}

void Control::setRollName(unsigned int typeIndex, const char * name) {
	this->rolls[typeIndex].name = String(name);
	this->rolls[typeIndex].preferences.putString("name", this->rolls[typeIndex].name);
}

String Control::getRollName(unsigned int typeIndex) const {
	return this->rolls[typeIndex].name;
}

void Control::saveMaxVelocity(int maxVelocity) {
	this->preferences.putInt("maxVelocity", maxVelocity);
}

int Control::getMaxVelocity() {
	return this->preferences.getInt("maxVelocity", 0);
}

void Control::setNetworkPassword(String networkPassword) {
	Network::PASSWORD = networkPassword;

	this->preferences.putString("netSsid", networkPassword);
}

void Control::setNetworkSsid(String networkSsid) {
	Network::SSID = networkSsid;

	this->preferences.putString("netSsid", networkSsid);
}

void Control::addGloog(GloogerEvent event, Status status, unsigned int data) {
	if(WiFi.status() != WL_CONNECTED) {
		// We lose this log
		return;
	}

	Gloog log;
	log.type = event;
	log.status = status;
	log.data = data;

	time_t now;
	struct tm timeinfo;
	if(!getLocalTime(&timeinfo)) {
		Serial.println("Failed to obtain time");
		log.unixtime = 0;
	}
	else {
		time(&log.unixtime);
	}

	this->gloogerQueue.push(log);
}
