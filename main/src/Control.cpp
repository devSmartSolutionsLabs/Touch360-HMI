#include "Control.hpp"

#include "Motor.hpp"

#include "Stone_HMI_Define.h"
#include "hmi_helpers.hpp"
#include "log_store.hpp"

extern HMI_ProtocolMsg hmi_msg;

static void startViewSync(void);

Control * Control::control = nullptr;

Control * Control::getInstance() {
	if(control == nullptr) {
		control = new Control();
		control->beginSerialPort(Serial2, 115200, SERIAL_8N1, 5, 14);
		startViewSync();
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

static int s_lastPaperState = -2;
static volatile bool s_view_known = false;
static bool s_radio_known = false;
static bool s_config_sent = false;
static unsigned int s_selectedRoll = 0;
static volatile uint32_t s_ui_generation = 0;

static uint32_t read_be_u32(const uint8_t *data);

static float read_be_float(const uint8_t *data) {
	const uint32_t bits = read_be_u32(data);
	float value;
	memcpy(&value, &bits, sizeof(value));
	return value;
}

static uint32_t read_be_u32(const uint8_t *data) {
	return ((uint32_t)data[0] << 24) | ((uint32_t)data[1] << 16) |
	       ((uint32_t)data[2] << 8) | (uint32_t)data[3];
}

static uint32_t read_le_u32(const uint8_t *data) {
	return ((uint32_t)data[3] << 24) | ((uint32_t)data[2] << 16) |
	       ((uint32_t)data[1] << 8) | (uint32_t)data[0];
}

static bool payload_is(const char *text) {
	const size_t length = strlen(text);
	return hmi_msg.len >= length && memcmp(hmi_msg.data, text, length) == 0;
}

static void updateViewFromPayload(Control *control) {	if (payload_is("home_page")) {
		control->view = Control::HOME;
	} else if (payload_is("configPage")) {
		control->view = Control::CONFIGURATION;
	} else if (payload_is("historyPage")) {
		control->view = Control::HISTORY;
	} else if (payload_is("sslPage")) {
		control->view = Control::CREDITS;
	} else {
		return;
	}
	s_view_known = true;
	Serial.printf("View: %s\n", (const char *)hmi_msg.data);
}

/* Radio button seleccionado: muestra las vueltas guardadas del rollo.
   Se permite cambiar de rollo en marcha o pausa sin reiniciar la cuenta. */
static void applyRadioToHmi(unsigned int index);

static void selectRoll(Control *control, unsigned int index) {
	if(index > 2) {
		index = 0;
	}
	const unsigned int spins = control->getRollQuantity(index);

	Motor *motor = Motor::getInstance();
	motor->setMaxSpinsQuantity(spins);
	const bool changed = control->getSelectedRoll() != (int)index;
	if(changed) {
		control->setSelectedRoll(index);
	}
	applyRadioToHmi(index);

	char text[16];
	snprintf(text, sizeof(text), "%u", spins);
	Stone_HMI_Set_Text("label", "lblSpinsTotal", text);

	if(changed) {
		log_event("RADIO_SYNC sel=%u spins=%u", index + 1, spins);
	}
	Serial.printf("Radio %u: spins=%u\n", index + 1, spins);
}

/* Marca en la HMI el rollo indicado y desmarca los otros dos. */
static void applyRadioToHmi(unsigned int index) {
	hmi_set_radio("typeSelected1", index == 0);
	hmi_set_radio("typeSelected2", index == 1);
	hmi_set_radio("typeSelected3", index == 2);
}

/* Envía a la HMI los valores de configuración guardados en NVS:
   spinners por rollo, slider de velocidad y nombres de rollo. */
static void sendConfigValues(Control *control) {
	for (unsigned int roll = 0; roll < CONTROL_ROLL_COUNT; ++roll) {
		const unsigned int spins = control->getRollQuantity(roll);
		char widget[16];
		snprintf(widget, sizeof(widget), "spinner%u1_%u4",
		         roll + 1, roll + 1);
		hmi_set_spinner(widget, (int)(spins % 10U),
		                (int)((spins / 10U) % 10U),
		                (int)((spins / 100U) % 10U),
		                (int)((spins / 1000U) % 10U));
	}

	hmi_set_slider("slider1", control->getMaxVelocity());

	String names[CONTROL_ROLL_COUNT];
	const char *namePointers[CONTROL_ROLL_COUNT];
	for (unsigned int index = 0; index < CONTROL_ROLL_COUNT; ++index) {
		names[index] = control->getRollName(index);
		namePointers[index] = names[index].c_str();
	}
	Stone_HMI_Set_Text_Ex("edit", "edtPaper1_3", namePointers,
	                      CONTROL_ROLL_COUNT);

	/* Bloqueo de spinners y slider según el estado de máquina. */
	const MachineState state = Motor::getInstance()->getState();
	const bool configLocked = state == MachineState::RUNNING ||
	                          state == MachineState::PAUSED ||
	                          state == MachineState::STOPPED;
	static const char *spinnerWidgets[] = {
		"spinner11", "spinner12", "spinner13", "spinner14",
		"spinner21", "spinner22", "spinner23", "spinner24",
		"spinner31", "spinner32", "spinner33", "spinner34",
	};
	for (size_t index = 0;
	     index < sizeof(spinnerWidgets) / sizeof(spinnerWidgets[0]);
	     ++index) {
		Stone_HMI_Set_Enable(spinnerWidgets[index], !configLocked);
	}
	Stone_HMI_Set_Enable("edtPaper1", !configLocked);
	Stone_HMI_Set_Enable("edtPaper2", !configLocked);
	Stone_HMI_Set_Enable("edtPaper3", !configLocked);
	Stone_HMI_Set_Enable("slider1", state != MachineState::STOPPED);

	s_config_sent = true;
}

/* Nombre editado (0x1070): nombre del widget + texto. */
static bool handleEditName(Control *control) {
	/* En RUNNING/PAUSED/STOPPED los nombres están bloqueados. */
	const MachineState state = Motor::getInstance()->getState();
	if (state == MachineState::RUNNING ||
	    state == MachineState::PAUSED ||
	    state == MachineState::STOPPED) {
		sendConfigValues(control);
		return true;
	}

	static const char *edits[] = {"edtPaper1", "edtPaper2", "edtPaper3"};

	for (unsigned int index = 0; index < 3; ++index) {
		const size_t name_length = strlen(edits[index]);
		if (hmi_msg.len <= name_length) {
			continue;
		}
		if (memcmp(hmi_msg.data, edits[index], name_length) != 0) {
			continue;
		}

		size_t text_length = hmi_msg.len - name_length;
		if (text_length >= 64) {
			text_length = 63;
		}
		char text[64];
		memcpy(text, hmi_msg.data + name_length, text_length);
		text[text_length] = '\0';
		while (text_length > 0 &&
		       ((unsigned char)text[text_length - 1] < 0x20 ||
		        (unsigned char)text[text_length - 1] == 0x7f)) {
			text[--text_length] = '\0';
		}
		if (text_length == 0) {
			return true;
		}

		control->setRollName(index, text);
		++s_ui_generation;
		Serial.printf("Edit roll %u name='%s'\n", index + 1, text);
		return true;
	}
	return false;
}

/* Spinners de configuración (0x1081): nombre + valor de 4 bytes. Cada dígito
   se guarda en el rollo correspondiente (NVS) y actualiza el total. */
static bool handleSpinner(Control *control) {
	/* En RUNNING/PAUSED/STOPPED los spinners están bloqueados. */
	const MachineState state = Motor::getInstance()->getState();
	if (state == MachineState::RUNNING ||
	    state == MachineState::PAUSED ||
	    state == MachineState::STOPPED) {
		sendConfigValues(control);
		return true;
	}

	static const struct {
		const char *name;
		unsigned int roll;
		unsigned int position;
	} spinners[] = {
		{"spinner11", 0, 0}, {"spinner12", 0, 1},
		{"spinner13", 0, 2}, {"spinner14", 0, 3},
		{"spinner21", 1, 0}, {"spinner22", 1, 1},
		{"spinner23", 1, 2}, {"spinner24", 1, 3},
		{"spinner31", 2, 0}, {"spinner32", 2, 1},
		{"spinner33", 2, 2}, {"spinner34", 2, 3},
	};

	for (size_t index = 0; index < sizeof(spinners) / sizeof(spinners[0]);
	     ++index) {
		const size_t name_length = strlen(spinners[index].name);
		if (hmi_msg.len < name_length + 4) {
			continue;
		}
		if (memcmp(hmi_msg.data, spinners[index].name, name_length) != 0) {
			continue;
		}

		uint32_t value = read_be_u32(hmi_msg.data + name_length);
		if (value > 9) {
			value = read_le_u32(hmi_msg.data + name_length);
		}
		if (value > 9) {
			return true;
		}

		control->setRollQuantity(spinners[index].roll,
		                         spinners[index].position, value);
		const unsigned int total =
		    control->getRollQuantity(spinners[index].roll);

		/* El label del Home solo refleja el rollo seleccionado; editar los
		 * spinners de otro rollo no debe cambiar las vueltas totales. */
		if (spinners[index].roll == s_selectedRoll) {
			char text[16];
			snprintf(text, sizeof(text), "%u", total);
			Stone_HMI_Set_Text("label", "lblSpinsTotal", text);
			Motor::getInstance()->setMaxSpinsQuantity(total);
		}

		Serial.printf("Spinner %s=%u -> roll %u total %u\n",
		              spinners[index].name, value,
		              spinners[index].roll + 1, total);
		return true;
	}
	return false;
}

/* Al arrancar el ESP32, pregunta a la HMI qué ventana está mostrando.
   Reintenta hasta obtener respuesta (la HMI puede estar dormida). */
static void viewSyncTask(void *argument) {
	(void)argument;

	vTaskDelay(pdMS_TO_TICKS(1500));
	for (int attempt = 0; attempt < 30 && !s_view_known; ++attempt) {
		Stone_HMI_Get_Displayed_Win();
		if (!s_radio_known) {
			Stone_HMI_Get_Checked("typeSelected1");
			Stone_HMI_Get_Checked("typeSelected2");
			Stone_HMI_Get_Checked("typeSelected3");
		}
		vTaskDelay(pdMS_TO_TICKS(1000));
	}
	vTaskDelete(nullptr);
}

static void startViewSync(void) {
	xTaskCreate(viewSyncTask, "view_sync", 5120, nullptr, 3, nullptr);
}

/* La HMI solo atiende el UART mientras está despierta, así que este estado se
   envía durante el toque y al abrir ventana. Solo visibilidad y solo cuando
   cambia (o cuando se fuerza). */
static void sendPaperStatus(bool force) {
	Motor *motor = Motor::getInstance();
	const bool paperUpCut = motor->getPaperUpStatus() == Commodity::CUT;
	const bool paperDownCut = motor->getPaperDownStatus() == Commodity::CUT;
	const int state = (paperUpCut ? 1 : 0) | (paperDownCut ? 2 : 0);

	if (!force && state == s_lastPaperState) {
		return;
	}
	s_lastPaperState = state;

	hmi_set_image_visible("imgPaperUpV", !paperUpCut);
	hmi_set_image_visible("imgPaperUpX", paperUpCut);
	hmi_set_image_visible("imgPaperDownV", !paperDownCut);
	hmi_set_image_visible("imgPaperDownX", paperDownCut);
}

void Control::processMessage(unsigned char * message, size_t length, bool printable) {
	(void)message;
	(void)length;
	(void)printable;

	switch(hmi_msg.cmd) {
		case HMI_CMD_ACK_SYS_BOOT_CMD: { // La HMI arrancó: queda en home_page
			static TickType_t lastBoot = 0;
			const TickType_t now = xTaskGetTickCount();
			if (lastBoot != 0 &&
			    (now - lastBoot) < pdMS_TO_TICKS(1000)) {
				return;
			}
			lastBoot = now;

			this->view = HOME;
			s_view_known = true;

			/* La HMI arranca sin radio seleccionado: forzar el último
			   guardado en NVS y aplicarlo. */
			const unsigned int roll = s_selectedRoll;
			selectRoll(this, roll);
			applyRadioToHmi(roll);
			s_radio_known = true;
			sendConfigValues(this);

			/* Reafirmar el bloqueo de radios según el estado. */
			{
				const bool locked =
				    Motor::getInstance()->getState() ==
				        MachineState::RUNNING ||
				    Motor::getInstance()->getState() ==
				        MachineState::PAUSED ||
				    Motor::getInstance()->getState() ==
				        MachineState::STOPPED;
				Stone_HMI_Set_Enable("typeSelected1", !locked);
				Stone_HMI_Set_Enable("typeSelected2", !locked);
				Stone_HMI_Set_Enable("typeSelected3", !locked);
			}

			/* Refresco completo de la interfaz en el Watcher. */
			++s_ui_generation;

			sendPaperStatus(true);
			Stone_HMI_Get_Displayed_Win();
			return;
		}

		case HMI_CMD_ACK_WINDOW_GET_WINDOW: // 0x2001: respuesta a get_displayed_window
		case HMI_CMD_ACK_WINDOW_OPENED: // 0x2007: ventana abierta
			updateViewFromPayload(this);
			if (this->view == HOME) {
				/* Reafirmar el rollo seleccionado al volver a Home: evita
				   que la HMI muestre otro radio o vueltas totales erróneas. */
				selectRoll(this, s_selectedRoll);
				sendPaperStatus(true);
			} else if (this->view == CONFIGURATION) {
				sendConfigValues(this);
				selectRoll(this, s_selectedRoll);
			}
			return;

		case HMI_CMD_ACK_WIDGET_GET_XY: { // 0x0400: respuesta a get_xy
			Serial.print("HMI GET_XY: ");
			for (uint16_t i = 0; i < hmi_msg.len; i++) {
				Serial.print((char)hmi_msg.data[i]);
			}
			Serial.println();
			return;
		}

		case HMI_CMD_ACK_RADIO_BUTTON_STATE: { // 0x1031: respuesta a get_checked
			const bool checked =
			    hmi_msg.len > 0 &&
			    ((hmi_msg.data[hmi_msg.len - 1] & 0x01) != 0);
			unsigned int reported = 3;
			if (payload_is("typeSelected1")) {
				reported = 0;
			} else if (payload_is("typeSelected2")) {
				reported = 1;
			} else if (payload_is("typeSelected3")) {
				reported = 2;
			}
			if (!checked || reported > 2) {
				/* "Desmarcado": la exclusividad la decide el firmware. */
				return;
			}

			const MachineState state = Motor::getInstance()->getState();
			if (state == MachineState::RUNNING ||
			    state == MachineState::PAUSED ||
			    state == MachineState::STOPPED) {
				/* En marcha la selección no cambia. */
				applyRadioToHmi(s_selectedRoll);
				return;
			}

			if (!s_radio_known) {
				/* Primer sync tras arrancar: aceptar lo que reporte la HMI. */
				selectRoll(this, reported);
				s_radio_known = true;
				++s_ui_generation;
				Serial.printf("RADIO_SYNC boot sel=%u\n", reported + 1);
			} else {
				/* Ya hay selección confirmada: nunca dejamos que una
				   respuesta tardía de get_checked la cambie; solo
				   reafirmamos la exclusividad. */
				applyRadioToHmi(s_selectedRoll);
			}
			return;
		}

		case HMI_CMD_ACK_SLIDER_VALUE_CHANGING: // 0x1040
		case HMI_CMD_ACK_SLIDER_VALUE_CHANGED: // 0x1041
			/* En STOPPED el slider está bloqueado: reafirmar el valor. */
			if (Motor::getInstance()->getState() ==
			    MachineState::STOPPED) {
				hmi_set_slider("slider1", this->getMaxVelocity());
				Stone_HMI_Set_Enable("slider1", false);
				return;
			}
			if(hmi_msg.len >= 11 &&
			   memcmp(hmi_msg.data, "slider1", 7) == 0) {
				const float value = read_be_float(hmi_msg.data + 7);
				if(value >= 0.0f) {
					int velocity = (int)(value + 0.5f);
					Motor::getInstance()->setMaxAngularVelocity(velocity);
					if(hmi_msg.cmd == HMI_CMD_ACK_SLIDER_VALUE_CHANGED) {
						this->saveMaxVelocity(velocity);
					}
					Serial.printf("Slider: velocity=%d\n", velocity);
				}
			}
			return;

		case HMI_CMD_ACK_EDIT_GET_TEXT: // 0x1070: texto editado
			handleEditName(this);
			return;

		case HMI_CMD_ACK_TEXT_SELECTOR_GET_VALUE: // 0x1081: spinner
			handleSpinner(this);
			return;

		case HMI_CMD_ACK_RADIO_BUTTON_CLICK: { // 0x1030: radio button seleccionado
			/* En RUNNING/PAUSED/STOPPED los radios están bloqueados: ignorar
			   el cambio y reafirmar la selección y el bloqueo. */
			const MachineState state = Motor::getInstance()->getState();
			if (state == MachineState::RUNNING ||
			    state == MachineState::PAUSED ||
			    state == MachineState::STOPPED) {
				applyRadioToHmi(s_selectedRoll);
				Stone_HMI_Set_Enable("typeSelected1", false);
				Stone_HMI_Set_Enable("typeSelected2", false);
				Stone_HMI_Set_Enable("typeSelected3", false);
				return;
			}

			unsigned int clicked = 3;
			if (payload_is("typeSelected1")) {
				clicked = 0;
			} else if (payload_is("typeSelected2")) {
				clicked = 1;
			} else if (payload_is("typeSelected3")) {
				clicked = 2;
			}
			if (clicked > 2) {
				return;
			}

			/* Debounce: la HMI puede emitir el mismo click repetido. */
			static TickType_t lastClick = 0;
			static unsigned int lastIndex = 3;
			const TickType_t nowTick = xTaskGetTickCount();
			if (clicked == lastIndex && lastClick != 0 &&
			    (nowTick - lastClick) < pdMS_TO_TICKS(300)) {
				applyRadioToHmi(s_selectedRoll);
				return;
			}
			lastClick = nowTick;
			lastIndex = clicked;

			selectRoll(this, clicked);
			s_radio_known = true;
			++s_ui_generation;
			Serial.printf("RADIO_SYNC click sel=%u\n", clicked + 1);
			return;
		}

		case HMI_CMD_ACK_BUTTON_SYS:
		case HMI_CMD_ACK_BUTTON_USER:
			if (payload_is("btnConfig")) {
				Stone_HMI_Open_Win("configPage");
			}
			else if (payload_is("btnHome")) {
				Stone_HMI_Open_Win("home_page");
			}
			else if (payload_is("btnHistory")) {
				Stone_HMI_Open_Win("historyPage");
			}
			else if (payload_is("btnLogo")) {
				Stone_HMI_Open_Win("sslPage");
			}
			/* Botón START: acción según el estado de máquina. */
			else if (payload_is("btnStart")) {
				Motor *motor = Motor::getInstance();
				switch(motor->getState()) {
					case MachineState::IDLE:
						motor->startMachine();
						break;
					case MachineState::RUNNING:
						motor->pause();
						break;
					case MachineState::PAUSED:
						motor->resume();
						break;
					case MachineState::STOPPED:
						motor->acknowledge();
						break;
					case MachineState::COMPLETED:
						motor->restart();
						break;
					case MachineState::TEST:
						break;
				}
			}
			/* Botón STOP: siempre detiene, nunca resetea. */
			else if (payload_is("btnStop")) {
				Motor::getInstance()->stopByOperator();
			}

			/* La HMI está despierta durante el toque: aprovechamos para
			   refrescar los indicadores de papel. */
			if (!s_view_known) {
				Stone_HMI_Get_Displayed_Win();
			}
			if (!s_radio_known) {
				Stone_HMI_Get_Checked("typeSelected1");
				Stone_HMI_Get_Checked("typeSelected2");
				Stone_HMI_Get_Checked("typeSelected3");
			}
			if (!s_config_sent) {
				sendConfigValues(this);
			}
			sendPaperStatus(false);
			return;

		default:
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

	const int savedRoll = this->preferences.getInt("selectedRoll", 0);
	s_selectedRoll = (savedRoll >= 0 && savedRoll <= 2)
	                     ? (unsigned int)savedRoll
	                     : 0;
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

void Control::setSelectedRoll(int index) {
	if(index < 0 || index > 2) {
		index = 0;
	}
	s_selectedRoll = (unsigned int)index;
	this->preferences.putInt("selectedRoll", index);
}

int Control::getSelectedRoll() const {
	return (int)s_selectedRoll;
}

uint32_t Control::uiGeneration() const {
	return s_ui_generation;
}
