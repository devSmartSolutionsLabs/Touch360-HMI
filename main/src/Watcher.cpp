#include "Watcher.hpp"

#include <cstdint>

#include "Motor.hpp"
#include "network.hpp"
#include "Status.hpp"
#include "Stone_HMI_Define.h"
#include "hmi_helpers.hpp"

/* Interfaz de la página Home según la máquina de estados. */

Watcher::Watcher(const char *name) : Thread(name) {}

static const char *startTextFor(MachineState state) {
    switch (state) {
        case MachineState::IDLE:
            return "Iniciar";
        case MachineState::RUNNING:
            return "Pausar";
        case MachineState::PAUSED:
            return "Seguir";
        case MachineState::STOPPED:
            return "Nuevo";
        case MachineState::COMPLETED:
            return "Reiniciar";
        case MachineState::TEST:
            return "Iniciar";
    }
    return "Iniciar";
}

void Watcher::run(void *data) {
    (void)data;

    const TickType_t xDelay = 200 / portTICK_PERIOD_MS;
    Motor *motor = Motor::getInstance();

    String lastDebug;
    String lastStartText;
    String lastStopText;
    String lastSpinsText;
    String lastNames;
    int lastPaperUp = -1;
    int lastPaperDown = -1;
    int lastPercent = -1;
    uint64_t lastColor = 0;
    int lastImgStop = -1;
    int lastRadioEnabled = -1;
    int lastSpinnersEnabled = -1;
    int lastEditsEnabled = -1;
    int lastSliderEnabled = -1;
    bool initialized = false;
    int refreshCounter = 0;
    uint32_t lastGeneration = 0;

    while (true) {
        vTaskDelay(xDelay);

        /* La HMI arrancó: forzar refresco completo de la interfaz. */
        const uint32_t generation = this->control->uiGeneration();
        if (generation != lastGeneration) {
            lastGeneration = generation;
            initialized = false;
        }

        /* Bloqueos por estado, independientes de la página visible. */
        const MachineState state = motor->getState();

        const bool radiosEnabled =
            !(state == MachineState::RUNNING ||
              state == MachineState::PAUSED ||
              state == MachineState::STOPPED);
        if ((int)radiosEnabled != lastRadioEnabled) {
            Stone_HMI_Set_Enable("typeSelected1", radiosEnabled);
            Stone_HMI_Set_Enable("typeSelected2", radiosEnabled);
            Stone_HMI_Set_Enable("typeSelected3", radiosEnabled);
            lastRadioEnabled = radiosEnabled;
        }

        const bool spinnersEnabled = radiosEnabled;
        if ((int)spinnersEnabled != lastSpinnersEnabled) {
            static const char *spinnerWidgets[] = {
                "spinner11", "spinner12", "spinner13", "spinner14",
                "spinner21", "spinner22", "spinner23", "spinner24",
                "spinner31", "spinner32", "spinner33", "spinner34",
            };
            for (size_t index = 0;
                 index < sizeof(spinnerWidgets) / sizeof(spinnerWidgets[0]);
                 ++index) {
                Stone_HMI_Set_Enable(spinnerWidgets[index], spinnersEnabled);
            }
            lastSpinnersEnabled = spinnersEnabled;
        }

        /* Nombres de rollo (edit): mismo bloqueo que los spinners. */
        const bool editsEnabled = spinnersEnabled;
        if ((int)editsEnabled != lastEditsEnabled) {
            Stone_HMI_Set_Enable("edtPaper1", editsEnabled);
            Stone_HMI_Set_Enable("edtPaper2", editsEnabled);
            Stone_HMI_Set_Enable("edtPaper3", editsEnabled);
            lastEditsEnabled = editsEnabled;
        }

        const bool sliderEnabled = state != MachineState::STOPPED;
        if ((int)sliderEnabled != lastSliderEnabled) {
            Stone_HMI_Set_Enable("slider1", sliderEnabled);
            lastSliderEnabled = sliderEnabled;
        }

        if (this->control->view != Control::HOME) {
            continue;
        }

        /* Refresco completo cada 5 s y máximo de la barra al iniciar. */
        if (!initialized) {
            Stone_HMI_Set_Max("progress_bar", "barProgress", 100.0f);
        }
        if (++refreshCounter >= 25) {
            refreshCounter = 0;
            initialized = false;
        }

        const RunPhase phase = motor->getPhase();
        const StopReason reason = motor->getStopReason();
        const unsigned int current = motor->getCurrentSpinsQuantity();
        const unsigned int maxSpins = motor->getMaxSpinsQuantity();

        String info;
        switch (state) {
            case MachineState::IDLE:
                info = "off";
                break;
            case MachineState::TEST:
                info = "testing. Velocity " +
                       String(motor->getAngularVelocity());
                break;
            case MachineState::RUNNING:
                info = (phase == RunPhase::DECELERATING
                            ? "running with break. Velocity "
                            : "running. Velocity ") +
                       String(motor->getAngularVelocity());
                break;
            case MachineState::PAUSED:
                info = "paused";
                break;
            case MachineState::STOPPED:
                info = (reason == StopReason::PAPER_UP ||
                        reason == StopReason::PAPER_DOWN)
                           ? "paper cut"
                           : "stopped";
                break;
            case MachineState::COMPLETED:
                info = "finished";
                break;
        }

        char ip[16] = {};
        net_get_ip(ip, sizeof(ip));
        String debug = "Motor " + info + " | " + String(ip);
        if (!initialized || debug != lastDebug) {
            Stone_HMI_Set_Text("label", "lbDebug", debug.c_str());
            lastDebug = debug;
        }

        /* Etiquetas de los radio buttons: nombres de rollo desde NVS. */
        {
            String names[CONTROL_ROLL_COUNT];
            const char *namePointers[CONTROL_ROLL_COUNT];
            String combined;
            for (unsigned int index = 0; index < CONTROL_ROLL_COUNT;
                 ++index) {
                names[index] = this->control->getRollName(index);
                namePointers[index] = names[index].c_str();
                combined = combined + names[index] + "|";
            }
            if (!initialized || combined != lastNames) {
                Stone_HMI_Set_Text_Ex("label", "lblSelected1_3",
                                      namePointers, CONTROL_ROLL_COUNT);
                lastNames = combined;
            }
        }

        const char *startText = startTextFor(state);
        if (!initialized || lastStartText != startText) {
            Stone_HMI_Set_Text("button", "btnStart", startText);
            lastStartText = startText;
        }

        /* btnStop siempre "Parar". */
        if (!initialized || lastStopText != "Parar") {
            Stone_HMI_Set_Text("button", "btnStop", "Parar");
            lastStopText = "Parar";
        }

        const bool stopVisible = state != MachineState::RUNNING;
        if (!initialized || (int)stopVisible != lastImgStop) {
            hmi_set_image_visible("imgStop", stopVisible);
            lastImgStop = stopVisible;
        }

        /* Vueltas actuales: siempre. */
        String spinsText(current);
        if (!initialized || lastSpinsText != spinsText) {
            Stone_HMI_Set_Text("label", "lblSpinsCurrent", spinsText.c_str());
            lastSpinsText = spinsText;
        }

        /* Sensores de papel: mismo criterio que las vueltas (≤200 ms). */
        const bool paperUpCut =
            motor->getPaperUpStatus() == Commodity::CUT;
        if (!initialized || (int)paperUpCut != lastPaperUp) {
            hmi_set_image_visible("imgPaperUpV", !paperUpCut);
            hmi_set_image_visible("imgPaperUpX", paperUpCut);
            lastPaperUp = paperUpCut;
        }
        const bool paperDownCut =
            motor->getPaperDownStatus() == Commodity::CUT;
        if (!initialized || (int)paperDownCut != lastPaperDown) {
            hmi_set_image_visible("imgPaperDownV", !paperDownCut);
            hmi_set_image_visible("imgPaperDownX", paperDownCut);
            lastPaperDown = paperDownCut;
        }

        /* Barra: porcentaje de vueltas actuales sobre el objetivo. */
        int percent = 0;
        if (state == MachineState::COMPLETED) {
            percent = 100;
        } else if (maxSpins > 0) {
            percent = (int)((current * 100U + maxSpins / 2U) / maxSpins);
            if (percent > 100) {
                percent = 100;
            }
        }
        if (!initialized || percent != lastPercent) {
            hmi_set_progress("barProgress", percent);
            lastPercent = percent;
        }

        uint64_t color = lastColor;
        if (state == MachineState::RUNNING) {
            color = 4278190208ULL;
        } else {
            color = 4278190334ULL;
        }
        if (!initialized || color != lastColor) {
            Stone_HMI_Set_Color("barProgress", "fg_color", color);
            lastColor = color;
        }

        initialized = true;
    }
}

void Watcher::parseIncome(void *data) { (void)data; }
