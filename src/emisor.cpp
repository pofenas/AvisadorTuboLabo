#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include "macs.h"

// ===== CONFIGURACIÓN =====
const int PIN_FOTOCELULA = 20;
const int PIN_LED        = 8;

// Debounce en la ISR
volatile unsigned long lastISR = 0;
const unsigned long DEBOUNCE_MS = 500;

// ===== ESTADOS =====
enum Estado
 {
    ESPERA,
    AVISANDO
 };

Estado estadoActual = ESPERA;

// ===== VARIABLES =====
volatile bool flagDeteccion = false;
unsigned long lastBlink = 0;
bool ledState = false;
bool mensajeEnviado = false;
unsigned long ultimoEnvio = 0;
const unsigned long REPETIR_ENVIO_MS = 5000;

// ===== ESTRUCTURA DE DATOS =====
typedef struct struct_message
 {
    char  comando[16];
    float voltaje;
 } struct_message;

struct_message mensajeRecibido;
struct_message mensajeEnviar;

volatile bool flagResetRecibido = false;

// ===== ISR =====
void IRAM_ATTR isrFotocelula()
 {
    unsigned long ahora = millis();
    if (ahora - lastISR < DEBOUNCE_MS) return;
    lastISR = ahora;
    flagDeteccion = true;
 }

// ===== CALLBACKS ESP-NOW =====
volatile bool flagInfoBatRecibida = false;


void OnDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len)
 {
    memcpy(&mensajeRecibido, incomingData, sizeof(mensajeRecibido));

    if (strcmp(mensajeRecibido.comando, "RESET") == 0)
     {
        flagResetRecibido = true;
     }
    else if (strcmp(mensajeRecibido.comando, "INFO_BAT") == 0)
     {
        flagInfoBatRecibida = true;
     }
 }

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status)
 {
    Serial.print("Estado del envío: ");
    Serial.println(status == ESP_NOW_SEND_SUCCESS ? "ÉXITO" : "FALLO");
 }

// ===== FUNCIONES AUXILIARES =====
void entrarEspera()
 {
    estadoActual = ESPERA;
    mensajeEnviado = false;
    digitalWrite(PIN_LED, LOW);
    ledState = false;
    Serial.println("Estado: ESPERA");
 }

void entrarAvisando()
 {
    estadoActual = AVISANDO;
    mensajeEnviado = false;
    lastBlink = millis();
    ledState = false;
    Serial.println("Estado: AVISANDO");
 }

// ===== SETUP =====
void setup()
 {
    Serial.begin(115200);
    delay(500);

    Serial.println("\n=== EMISOR ESP-NOW - ESP32-C3 MINI ===");
    Serial.print("Mi MAC Address: ");
    Serial.println(WiFi.macAddress());

    pinMode(PIN_FOTOCELULA, INPUT_PULLDOWN);
    pinMode(PIN_LED, OUTPUT);
    digitalWrite(PIN_LED, LOW);

    WiFi.mode(WIFI_STA);

    if (esp_now_init() != ESP_OK)
     {
        Serial.println("Error al inicializar ESP-NOW");
        return;
     }

    esp_now_register_recv_cb(OnDataRecv);
    esp_now_register_send_cb(OnDataSent);

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, receptorMAC, 6);
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK)
     {
        Serial.println("Error al añadir el peer receptor");
        return;
     }

    attachInterrupt(digitalPinToInterrupt(PIN_FOTOCELULA), isrFotocelula, RISING);

    entrarEspera();

    Serial.println("Emisor listo.\n");
 }

// ===== LOOP =====
void loop()
 {
    unsigned long ahora = millis();

        // --- Información de batería del receptor ---
    if (flagInfoBatRecibida)
     {
        flagInfoBatRecibida = false;
        Serial.print("[INFO] Batería del receptor: ");
        Serial.print(mensajeRecibido.voltaje, 3);
        Serial.println(" V");
     }

    // --- 1. ¿Reset desde el receptor? ---
    if (flagResetRecibido)
     {
        flagResetRecibido = false;
        Serial.println("RESET recibido del receptor.");
        entrarEspera();
     }

    // --- 2. ¿Detección de bote? ---
    if (flagDeteccion && estadoActual == ESPERA)
     {
        flagDeteccion = false;
        Serial.println("Bote detectado. Iniciando aviso.");
        entrarAvisando();
     }
    else
     {
        // Si estamos en AVISANDO, ignoramos nuevas detecciones
        flagDeteccion = false;
     }

    // --- 3. Comportamiento en AVISANDO ---
    if (estadoActual == AVISANDO)
     {
        // Enviar el primer mensaje y repetir cada 5 s
        if (!mensajeEnviado || (ahora - ultimoEnvio >= REPETIR_ENVIO_MS))
         {
            strcpy(mensajeEnviar.comando, "BOTE_CAIDO");
            esp_now_send(receptorMAC, (uint8_t *) &mensajeEnviar, sizeof(mensajeEnviar));
            ultimoEnvio = ahora;
            mensajeEnviado = true;
            Serial.println("Mensaje BOTE_CAIDO enviado.");
         }

        // Parpadeo no bloqueante
        if (ahora - lastBlink >= 250)
         {
            lastBlink = ahora;
            ledState = !ledState;
            digitalWrite(PIN_LED, ledState ? HIGH : LOW);
         }
     }
 }