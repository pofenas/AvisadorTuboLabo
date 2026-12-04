#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include "macs.h"

// TODO: reisar el tema de la batería. Creo que avisa sin venor a cuento. Si no esta claro, eliminar.

// ===== CONFIGURACIÓN =====
// Pines
const int PIN_BATERIA   = 0;
const int PIN_PULSADOR  = 6;
const int PIN_ZUMBADOR  = 7;
const int PIN_LED_AZUL  = 8;
const int PIN_LED_AMAR  = 9;
const int PIN_LED_VERDE = 10;
const int PIN_LED_BLANC = 20;
const int PIN_LED_ROJO  = 21;

// Secuencia de LEDs
const int LEDS_SECUENCIA[] = {PIN_LED_AZUL, PIN_LED_AMAR, PIN_LED_VERDE, PIN_LED_BLANC};
const int NUM_LEDS_SECUENCIA = sizeof(LEDS_SECUENCIA) / sizeof(LEDS_SECUENCIA[0]);

// Tiempos
const unsigned long INTERVALO_SECUENCIA = 250;
const unsigned long DEBOUNCE_PULSADOR   = 50;

// ===== BATERÍA =====
const float VREF   = 3.3f;
const int   ADC_MAX = 4095;
const float R1     = 100000.0f;
const float R2     = 100000.0f;
const float UMBRAL_BATERIA = 2.3f;

// Aviso de batería baja
const unsigned long INTERVALO_AVISO_BATERIA = 5000;
const unsigned int  FRECUENCIA_AVISO_BATERIA = 220;   // Tono grave
const unsigned long DURACION_AVISO_BATERIA   = 200;

unsigned long ultimoAvisoBateria = 0;
bool avisoBateriaSonando = false;
unsigned long inicioAvisoBateria = 0;
bool bateriaBaja = false;
unsigned long ultimoEnvioBateria = 0;
const unsigned long INTERVALO_ENVIO_BATERIA = 10000;

// ===== ESTADOS =====
enum Estado
 {
    STANDBY,
    ALARMA
 };

Estado estadoActual = STANDBY;

// ===== VARIABLES GLOBALES =====
unsigned long ultimoCambioSecuencia = 0;
unsigned long ultimoDebouncePulsador = 0;
int indiceSecuencia = 0;
int direccionSecuencia = 1;

volatile bool flagMensajeRecibido = false;

bool zumbadorActivo = false;

// Melodía de alarma
struct Nota
 {
    unsigned int frecuencia;
    unsigned int duracion;
 };

const Nota MELODIA_ALARMA[] =
 {
    {880,  120},
    {1175, 120},
    {1568, 120},
    {1175, 120},
    {880,  120},
    {0,    100},
    {880,  120},
    {1175, 120},
    {1568, 200},
    {0,    150},
    {1568, 120},
    {1175, 120},
    {880,  300}
 };

const int NUM_NOTAS_MELODIA = sizeof(MELODIA_ALARMA) / sizeof(MELODIA_ALARMA[0]);

int notaActual = 0;
unsigned long inicioNota = 0;
bool melodiaActiva = false;

// ===== ESTRUCTURA DE DATOS =====
typedef struct struct_message
 {
    char  comando[16];
    float voltaje;
 } struct_message;

struct_message mensajeRecibido;
struct_message mensajeEnviar;

// ===== FUNCIONES AUXILIARES =====

void apagarLedsSecuencia()
 {
    for (int i = 0; i < NUM_LEDS_SECUENCIA; i++)
     {
        digitalWrite(LEDS_SECUENCIA[i], LOW);
     }
 }

// --- Melodía no bloqueante ---
void iniciarMelodia()
 {
    notaActual = 0;
    melodiaActiva = true;
    inicioNota = millis();
    const Nota &n = MELODIA_ALARMA[0];
    if (n.frecuencia > 0)
     {
        tone(PIN_ZUMBADOR, n.frecuencia);
        zumbadorActivo = true;
     }
    else
     {
        noTone(PIN_ZUMBADOR);
        zumbadorActivo = false;
     }
 }

void pararMelodia()
 {
    melodiaActiva = false;
    if (zumbadorActivo)
     {
        noTone(PIN_ZUMBADOR);
        zumbadorActivo = false;
     }
 }

void actualizarMelodia()
 {
    if (!melodiaActiva) return;

    unsigned long ahora = millis();
    const Nota &n = MELODIA_ALARMA[notaActual];

    if (ahora - inicioNota >= n.duracion)
     {
        notaActual = (notaActual + 1) % NUM_NOTAS_MELODIA;
        inicioNota = ahora;

        const Nota &sig = MELODIA_ALARMA[notaActual];
        if (sig.frecuencia > 0)
         {
            tone(PIN_ZUMBADOR, sig.frecuencia);
            zumbadorActivo = true;
         }
        else
         {
            noTone(PIN_ZUMBADOR);
            zumbadorActivo = false;
         }
     }
 }

// --- Lectura de batería ---
float leerVoltajeBateria()
 {
    const int N = 16;
    long suma = 0;
    for (int i = 0; i < N; i++)
     {
        suma += analogRead(PIN_BATERIA);
     }
    float adcMedio = (float)suma / N;
    float vAdc = adcMedio * VREF / ADC_MAX;
    float vBat = vAdc * (R1 + R2) / R2;
    return vBat;
 }

// --- Gestión del aviso de batería baja ---
void actualizarAvisoBateria()
 {
    unsigned long ahora = millis();

    // Si ya está sonando el pitido, comprobar si hay que pararlo
    if (avisoBateriaSonando && (ahora - inicioAvisoBateria >= DURACION_AVISO_BATERIA))
     {
        // Solo paramos si la melodía de alarma no está usando el zumbador
        if (!melodiaActiva)
         {
            noTone(PIN_ZUMBADOR);
            zumbadorActivo = false;
         }
        avisoBateriaSonando = false;
     }

    // Encender/apagar el LED rojo según el estado
    if (bateriaBaja)
     {
        digitalWrite(PIN_LED_ROJO, HIGH);

        // Disparar un nuevo pitido cada 5 s
        if (ahora - ultimoAvisoBateria >= INTERVALO_AVISO_BATERIA)
         {
            ultimoAvisoBateria = ahora;
            inicioAvisoBateria = ahora;
            avisoBateriaSonando = true;

            // Solo emitimos si el zumbador no está ocupado con la melodía de alarma
            if (!melodiaActiva)
             {
                tone(PIN_ZUMBADOR, FRECUENCIA_AVISO_BATERIA);
                zumbadorActivo = true;
             }
         }
     }
    else
     {
        digitalWrite(PIN_LED_ROJO, LOW);
     }
 }

// --- Estados ---
void entrarStandby()
 {
    estadoActual = STANDBY;
    pararMelodia();
    apagarLedsSecuencia();
    digitalWrite(PIN_LED_AZUL, HIGH);
    Serial.println("Estado: STANDBY");
 }

void entrarAlarma()
 {
    estadoActual = ALARMA;
    indiceSecuencia = 0;
    direccionSecuencia = 1;
    ultimoCambioSecuencia = millis();
    apagarLedsSecuencia();
    iniciarMelodia();
    Serial.println("Estado: ALARMA");
 }

// ===== CALLBACKS ESP-NOW =====
void OnDataRecv(const uint8_t *mac, const uint8_t *incomingData, int len)
 {
    memcpy(&mensajeRecibido, incomingData, sizeof(mensajeRecibido));
    flagMensajeRecibido = true;
 }

void OnDataSent(const uint8_t *mac_addr, esp_now_send_status_t status)
 {
    Serial.print("Estado del envío: ");
    Serial.println(status == ESP_NOW_SEND_SUCCESS ? "ÉXITO" : "FALLO");
 }

// ===== SETUP =====
void setup()
 {
    Serial.begin(115200);
    delay(500);

    Serial.println("\n=== RECEPTOR ESP-NOW - ESP32-C3 MINI ===");
    Serial.print("Mi MAC Address: ");
    Serial.println(WiFi.macAddress());
    Serial.println("(Anota esta MAC para el emisor)");

    pinMode(PIN_BATERIA, INPUT);
    pinMode(PIN_PULSADOR, INPUT_PULLUP);
    pinMode(PIN_ZUMBADOR, OUTPUT);
    pinMode(PIN_LED_AZUL, OUTPUT);
    pinMode(PIN_LED_AMAR, OUTPUT);
    pinMode(PIN_LED_VERDE, OUTPUT);
    pinMode(PIN_LED_BLANC, OUTPUT);
    pinMode(PIN_LED_ROJO, OUTPUT);

    apagarLedsSecuencia();
    digitalWrite(PIN_LED_ROJO, LOW);

    analogSetPinAttenuation(PIN_BATERIA, ADC_11db);

    // Lectura inicial de batería
    float vBat = leerVoltajeBateria();
    Serial.print("Tensión de batería al arrancar: ");
    Serial.print(vBat, 3);
    Serial.println(" V");

    WiFi.mode(WIFI_STA);

    if (esp_now_init() != ESP_OK)
     {
        Serial.println("Error al inicializar ESP-NOW");
        return;
     }

    esp_now_register_recv_cb(OnDataRecv);
    esp_now_register_send_cb(OnDataSent);

    esp_now_peer_info_t peerInfo = {};
    memcpy(peerInfo.peer_addr, emisorMAC, 6);
    peerInfo.channel = 0;
    peerInfo.encrypt = false;

    if (esp_now_add_peer(&peerInfo) != ESP_OK)
     {
        Serial.println("Error al añadir el peer emisor");
        return;
     }

    entrarStandby();

    Serial.println("Receptor listo.\n");
 }

// ===== LOOP =====
void loop()
 {
    unsigned long ahora = millis();

    // --- 1. Leer batería y actualizar estado ---
    float vBat = leerVoltajeBateria();
    bateriaBaja = (vBat < UMBRAL_BATERIA);

    // --- Enviar tensión de batería al emisor cada 10 s ---
    if (ahora - ultimoEnvioBateria >= INTERVALO_ENVIO_BATERIA)
     {
        ultimoEnvioBateria = ahora;
        strcpy(mensajeEnviar.comando, "INFO_BAT");
        mensajeEnviar.voltaje = vBat;
        esp_now_send(emisorMAC, (uint8_t *) &mensajeEnviar, sizeof(mensajeEnviar));
     }

    // --- 2. Aviso de batería baja (LED rojo + pitido) ---
    actualizarAvisoBateria();

    // --- 3. Procesar mensaje recibido ---
    if (flagMensajeRecibido)
     {
        flagMensajeRecibido = false;
        if (estadoActual == STANDBY)
         {
            entrarAlarma();
         }
     }

    // --- 4. Comportamiento según estado ---
    if (estadoActual == ALARMA)
     {
        actualizarMelodia();

        if (ahora - ultimoCambioSecuencia >= INTERVALO_SECUENCIA)
         {
            ultimoCambioSecuencia = ahora;
            apagarLedsSecuencia();

            indiceSecuencia += direccionSecuencia;

            if (indiceSecuencia >= NUM_LEDS_SECUENCIA)
             {
                indiceSecuencia = NUM_LEDS_SECUENCIA - 2;
                direccionSecuencia = -1;
             }
            else if (indiceSecuencia < 0)
             {
                indiceSecuencia = 1;
                direccionSecuencia = 1;
             }

            digitalWrite(LEDS_SECUENCIA[indiceSecuencia], HIGH);
         }

        if (digitalRead(PIN_PULSADOR) == LOW)
         {
            if (ahora - ultimoDebouncePulsador >= DEBOUNCE_PULSADOR)
             {
                ultimoDebouncePulsador = ahora;
                Serial.println("Pulsador activado. Enviando reset al emisor...");

                strcpy(mensajeEnviar.comando, "RESET");
                esp_now_send(emisorMAC, (uint8_t *) &mensajeEnviar, sizeof(mensajeEnviar));

                entrarStandby();
             }
         }
     }
    else
     {
        digitalWrite(PIN_LED_AZUL, HIGH);
     }
 }