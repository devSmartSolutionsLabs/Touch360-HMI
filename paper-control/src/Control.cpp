#include "Control.hpp"
#include "Motor.hpp"

#include "Stone_HMI_Define.h"

extern HMI_ProtocolMsg hmi_msg;

Control * Control::control = nullptr;

Control * Control::getInstance() {
	if(control == nullptr) {
		control = new Control();
		control->beginSerialPort(Serial2, 115200, SERIAL_8N1, 5, 14);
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
			if (strncmp("btnConfig",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("configPage");
				return;
			}
			if (strncmp("btnHome",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("home_page");
				return;
			}
			if (strncmp("btnHistory",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("historyPage");
				return;
			}
			if (strncmp("btnLogo",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Stone_HMI_Open_Win("sslPage");
				return;
			}

			/* Buttons for control working (play/pause/stop) */
			if (strncmp("btnStart",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Motor::getInstance()->toggleStatus();
				return;
			}
			if (strncmp("btnStop",(const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				Motor::getInstance()->halt();
				Motor::getInstance()->resetCurrentSpinsQuantity();
				Stone_HMI_Set_Text("label", "lblSpinsCurrent", "0");
				Stone_HMI_Set_Text("button", "btnStart", "Iniciar");
				Stone_HMI_Set_Visible("imgStop", true);
				return;
			}

			return;

		case HMI_CMD_ACK_RADIO_BUTTON_CLICK:
			if (strncmp("typeSelected1", (const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				char buf[5];
				snprintf(buf, sizeof(buf), "%u", this->getRollQuantity(0));
				Stone_HMI_Set_Text("label", "lblSpinsTotal", buf);
				Motor::getInstance()->setMaxSpinsQuantity(this->getRollQuantity(0));
				return;
			}
			if (strncmp("typeSelected2", (const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				char buf[5];
				snprintf(buf, sizeof(buf), "%u", this->getRollQuantity(1));
				Stone_HMI_Set_Text("label", "lblSpinsTotal", buf);
				Motor::getInstance()->setMaxSpinsQuantity(this->getRollQuantity(1));
				return;
			}
			if (strncmp("typeSelected3", (const char*) hmi_msg.data, hmi_msg.len - 3) == 0) {
				char buf[5];
				snprintf(buf, sizeof(buf), "%u", this->getRollQuantity(2));
				Stone_HMI_Set_Text("label", "lblSpinsTotal", buf);
				Motor::getInstance()->setMaxSpinsQuantity(this->getRollQuantity(2));
				return;
			}

			return;
	}
}

Control::Control() : view(HOME) {
	unsigned int rollIndex = (sizeof(this->rolls) / sizeof(*this->rolls));
	char strRoll[5];
	while(rollIndex--) {
		sprintf(strRoll, "roll%d", rollIndex);
		this->rolls[rollIndex].preferences.begin(strRoll, false);
		this->rolls[rollIndex].maxSpinsQuantity = this->rolls[rollIndex].preferences.getUInt("spins", 0);
		this->rolls[rollIndex].name = this->rolls[rollIndex].preferences.getString("name", strRoll);
	}

	this->preferences.begin("global", false);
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
