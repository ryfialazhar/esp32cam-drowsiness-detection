/* Edge Impulse Arduino examples
 * Copyright (c) 2022 EdgeImpulse Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

// ESP32-S3 port; tested target: Arduino ESP32 core 2.0.17
// https://github.com/espressif/arduino-esp32/releases/tag/2.0.4

/* Includes ---------------------------------------------------------------- */
#include <klasifikasi_kantuk2_inferencing.h>
#include "edge-impulse-sdk/dsp/image/image.hpp"

#include "esp_camera.h"
#include <WiFi.h>
#include "esp_http_server.h"
#include "web_page.h"

// ---------------------------------------------------------------------------
// Web view: the ESP32-S3 opens its own Wi-Fi hotspot. Connect a phone or laptop
// to it and open http://192.168.4.1 to see the camera image and the detection.
// ---------------------------------------------------------------------------
#define WIFI_SSID     "Deteksi-Kantuk"
#define WIFI_PASSWORD "kantuk123"      // at least 8 characters

// ---------------------------------------------------------------------------
// ESP32-S3 version of the drowsiness detector.
// Select ONE board below. Pin maps follow arduino-esp32 camera_pins.h.
//   CAMERA_MODEL_ESP32S3_EYE : Espressif ESP32-S3-EYE and the common
//                              "ESP32-S3-WROOM CAM" boards (e.g. Freenove)
//   CAMERA_MODEL_XIAO_ESP32S3: Seeed Studio XIAO ESP32S3 Sense
// On the ESP32-S3, ESP-NN uses its SIMD (assembly) kernels, so inference is
// expected to be much faster than on the original ESP32. Use the V5 S3 library
// (fully connected fix + ESP32-S3 CONV padding fix), or the diagnostic library
// with ABL_CONV_EDGE_FIX 1.
// ---------------------------------------------------------------------------
#define CAMERA_MODEL_ESP32S3_EYE
// #define CAMERA_MODEL_XIAO_ESP32S3

#if defined(CAMERA_MODEL_ESP32S3_EYE)
#define PWDN_GPIO_NUM    -1
#define RESET_GPIO_NUM   -1
#define XCLK_GPIO_NUM    15
#define SIOD_GPIO_NUM     4
#define SIOC_GPIO_NUM     5
#define Y9_GPIO_NUM      16
#define Y8_GPIO_NUM      17
#define Y7_GPIO_NUM      18
#define Y6_GPIO_NUM      12
#define Y5_GPIO_NUM      10
#define Y4_GPIO_NUM       8
#define Y3_GPIO_NUM       9
#define Y2_GPIO_NUM      11
#define VSYNC_GPIO_NUM    6
#define HREF_GPIO_NUM     7
#define PCLK_GPIO_NUM    13
#define BUZZER_PIN       -1   // no buzzer; set e.g. 14 if you add one (+ to GPIO, - to GND)

#elif defined(CAMERA_MODEL_XIAO_ESP32S3)
#define PWDN_GPIO_NUM    -1
#define RESET_GPIO_NUM   -1
#define XCLK_GPIO_NUM    10
#define SIOD_GPIO_NUM    40
#define SIOC_GPIO_NUM    39
#define Y9_GPIO_NUM      48
#define Y8_GPIO_NUM      11
#define Y7_GPIO_NUM      12
#define Y6_GPIO_NUM      14
#define Y5_GPIO_NUM      16
#define Y4_GPIO_NUM      18
#define Y3_GPIO_NUM      17
#define Y2_GPIO_NUM      15
#define VSYNC_GPIO_NUM   38
#define HREF_GPIO_NUM    47
#define PCLK_GPIO_NUM    13
#define BUZZER_PIN       -1   // no buzzer; set e.g. 2 (pin D1) if you add one

#else
#error "Camera model not selected"
#endif

// Camera orientation: the face must appear upright on the web page, because the
// model was trained on upright images. Set CAMERA_VFLIP to 1 if the image is upside
// down. CAMERA_HMIRROR (left-right) does not matter for the model.
#define CAMERA_VFLIP      1
#define CAMERA_HMIRROR    0

/* Constant defines -------------------------------------------------------- */
#define EI_CAMERA_RAW_FRAME_BUFFER_COLS           320
#define EI_CAMERA_RAW_FRAME_BUFFER_ROWS           240
#define EI_CAMERA_FRAME_BYTE_SIZE                 3

// Drowsiness alarm settings (class names: fokus = alert, kantuk = drowsy)
#define KANTUK_THRESHOLD      0.70f  // minimum drowsy score
#define KANTUK_DURATION_MS    1500   // drowsy must persist this long before the alarm sounds
unsigned long kantukStartTime = 0;   // 0 = not currently drowsy
bool alertActive = false;
volatile bool buzzerMuted = false;   // can be toggled from the web page

// Shared state between the inference loop and the web server task
#define JPG_MAX_BYTES (64 * 1024)
static uint8_t *latest_jpg = nullptr;      // last camera frame (JPEG)
static size_t latest_jpg_len = 0;
static uint8_t *send_jpg = nullptr;        // copy used by the web server
static uint8_t *pending_jpg = nullptr;     // frame being classified (not yet published)
static size_t pending_jpg_len = 0;
static uint32_t pending_brightness = 0;
static SemaphoreHandle_t state_mutex = nullptr;
static httpd_handle_t web_server = nullptr;

struct DetectionState {
    float fokus = 0.0f;
    float kantuk = 0.0f;
    uint32_t dsp_ms = 0;
    uint32_t cls_ms = 0;
    uint32_t frames = 0;
    float fps = 0.0f;
    uint32_t drowsy_ms = 0;      // how long the drowsy score has stayed above the threshold
    bool alarm = false;
    uint32_t brightness = 0;
    uint32_t t_ms = 0;           // millis() when this result was produced
} det_state;

/* Alarm output ------------------------------------------------------------- */
// The board's RGB LED (WS2812 on GPIO 48 on ESP32-S3 WROOM CAM / Freenove boards)
// shows the state: green = alert (fokus), yellow = eyes closed (kantuk),
// red blinking = alarm. A buzzer is optional: set BUZZER_PIN to -1 if none.
#define USE_RGB_LED    1     // 1 = on-board RGB LED (WS2812); 0 = plain LED on LED_PIN
#define RGB_LED_PIN    48
#define LED_PIN        2     // used only when USE_RGB_LED is 0 (LED + resistor to GND)
#define RGB_BRIGHTNESS 40    // 0-255

static void led_rgb(uint8_t r, uint8_t g, uint8_t b) {
#if USE_RGB_LED
    neopixelWrite(RGB_LED_PIN, r * RGB_BRIGHTNESS / 255, g * RGB_BRIGHTNESS / 255, b * RGB_BRIGHTNESS / 255);
#else
    digitalWrite(LED_PIN, (r || g || b) ? HIGH : LOW);
#endif
}

static void indicator_init() {
#if !USE_RGB_LED
    pinMode(LED_PIN, OUTPUT);
#endif
    led_rgb(0, 0, 0);
    if (BUZZER_PIN >= 0) { pinMode(BUZZER_PIN, OUTPUT); noTone(BUZZER_PIN); }
}

static void buzzer_set(bool on) {
    if (BUZZER_PIN < 0) return;
    if (on) tone(BUZZER_PIN, 2000); else noTone(BUZZER_PIN);
}

// state: 0 = fokus, 1 = kantuk (eyes closed, alarm not yet), 2 = alarm
static void indicator_update(int state) {
    if (state == 2) {
        bool on = (millis() / 250) % 2;          // blink 2 Hz
        led_rgb(on ? 255 : 0, 0, 0);
    } else if (state == 1) {
        led_rgb(255, 160, 0);                    // yellow
    } else {
#if USE_RGB_LED
        led_rgb(0, 255, 0);                      // green
#else
        led_rgb(0, 0, 0);                        // plain LED off when alert
#endif
    }
}

/* Private variables ------------------------------------------------------- */
static bool debug_nn = false; // Set this to true to see e.g. features generated from the raw signal
static bool is_initialised = false;
uint8_t *snapshot_buf; //points to the output of the capture

static camera_config_t camera_config = {
    .pin_pwdn = PWDN_GPIO_NUM,
    .pin_reset = RESET_GPIO_NUM,
    .pin_xclk = XCLK_GPIO_NUM,
    .pin_sscb_sda = SIOD_GPIO_NUM,
    .pin_sscb_scl = SIOC_GPIO_NUM,

    .pin_d7 = Y9_GPIO_NUM,
    .pin_d6 = Y8_GPIO_NUM,
    .pin_d5 = Y7_GPIO_NUM,
    .pin_d4 = Y6_GPIO_NUM,
    .pin_d3 = Y5_GPIO_NUM,
    .pin_d2 = Y4_GPIO_NUM,
    .pin_d1 = Y3_GPIO_NUM,
    .pin_d0 = Y2_GPIO_NUM,
    .pin_vsync = VSYNC_GPIO_NUM,
    .pin_href = HREF_GPIO_NUM,
    .pin_pclk = PCLK_GPIO_NUM,

    //XCLK 20MHz or 10MHz for OV2640 double FPS (Experimental)
    .xclk_freq_hz = 20000000,
    .ledc_timer = LEDC_TIMER_0,
    .ledc_channel = LEDC_CHANNEL_0,

    .pixel_format = PIXFORMAT_JPEG, //YUV422,GRAYSCALE,RGB565,JPEG
    .frame_size = FRAMESIZE_QVGA,    //QQVGA-UXGA Do not use sizes above QVGA when not JPEG

    .jpeg_quality = 12, //0-63 lower number means higher quality
    .fb_count = 1,       //if more than one, i2s runs in continuous mode. Use only with JPEG
    .fb_location = CAMERA_FB_IN_PSRAM,
    .grab_mode = CAMERA_GRAB_WHEN_EMPTY,
};

/* Function definitions ------------------------------------------------------- */
bool ei_camera_init(void);
void ei_camera_deinit(void);
bool ei_camera_capture(uint32_t img_width, uint32_t img_height, uint8_t *out_buf) ;
void start_web();

/**
* @brief      Arduino setup function
*/
void setup()
{
    // put your setup code here, to run once:
    Serial.begin(115200);

    indicator_init();   // LED off, buzzer (if any) off

    // Buffers and lock for the web view (in PSRAM)
    latest_jpg = (uint8_t*)ps_malloc(JPG_MAX_BYTES);
    send_jpg = (uint8_t*)ps_malloc(JPG_MAX_BYTES);
    pending_jpg = (uint8_t*)ps_malloc(JPG_MAX_BYTES);
    state_mutex = xSemaphoreCreateMutex();

    // Allocate the image buffer once (avoids a memory leak)
    snapshot_buf = (uint8_t*)malloc(EI_CAMERA_RAW_FRAME_BUFFER_COLS * EI_CAMERA_RAW_FRAME_BUFFER_ROWS * EI_CAMERA_FRAME_BYTE_SIZE);
    if (snapshot_buf == nullptr) {
        Serial.println("ERR: Failed to allocate snapshot buffer!");
        while (true) { delay(1000); }
    }

    // On the ESP32-S3, Serial may be the native USB port. Wait at most 3 s for
    // a Serial Monitor so the detector also runs on a power adapter alone.
    unsigned long t0 = millis();
    while (!Serial && millis() - t0 < 3000) { delay(10); }
    Serial.println("Edge Impulse Inferencing Demo");
    if (ei_camera_init() == false) {
        ei_printf("Failed to initialize Camera!\r\n");
    }
    else {
        ei_printf("Camera initialized\r\n");
    }

    start_web();

    ei_printf("\nStarting continious inference in 2 seconds...\n");
    ei_sleep(2000);
}

/**
* @brief      Get data and run inferencing
*
* @param[in]  debug  Get debug info if true
*/

void loop()
{
    // instead of wait_ms, we'll wait on the signal, this allows threads to cancel us...
    if (ei_sleep(5) != EI_IMPULSE_OK) {
        return;
    }

    ei::signal_t signal;
    signal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
    signal.get_data = &ei_camera_get_data;

    if (ei_camera_capture((size_t)EI_CLASSIFIER_INPUT_WIDTH, (size_t)EI_CLASSIFIER_INPUT_HEIGHT, snapshot_buf) == false) {
        ei_printf("Failed to capture image\r\n");
        return;
    }

    // Run the classifier
    ei_impulse_result_t result = { 0 };

    EI_IMPULSE_ERROR err = run_classifier(&signal, &result, debug_nn);
    if (err != EI_IMPULSE_OK) {
        ei_printf("ERR: Failed to run classifier (%d)\n", err);
        return;
    }

    // print the predictions
    ei_printf("Predictions (DSP: %d ms., Classification: %d ms., Anomaly: %d ms.): \n",
                result.timing.dsp, result.timing.classification, result.timing.anomaly);

    // This model is an image CLASSIFIER (not object detection),
    // so the scores are read from result.classification[]
    float kantukScore = 0.0f;
    ei_printf("Predictions:\r\n");
    for (uint16_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        ei_printf("  %s: %.5f\r\n", ei_classifier_inferencing_categories[i], result.classification[i].value);
        if (strcmp(ei_classifier_inferencing_categories[i], "kantuk") == 0) {
            kantukScore = result.classification[i].value;
        }
    }

    // Print anomaly result (if it exists)
#if EI_CLASSIFIER_HAS_ANOMALY
    ei_printf("Anomaly prediction: %.3f\r\n", result.anomaly);
#endif

#if EI_CLASSIFIER_HAS_VISUAL_ANOMALY
    ei_printf("Visual anomalies:\r\n");
    for (uint32_t i = 0; i < result.visual_ad_count; i++) {
        ei_impulse_result_bounding_box_t bb = result.visual_ad_grid_cells[i];
        if (bb.value == 0) {
            continue;
        }
        ei_printf("  %s (%f) [ x: %u, y: %u, width: %u, height: %u ]\r\n",
                bb.label,
                bb.value,
                bb.x,
                bb.y,
                bb.width,
                bb.height);
    }
#endif

    // Alarm logic: the buzzer sounds only if DROWSY is detected
    // continuously for KANTUK_DURATION_MS
    unsigned long now = millis();
    if (kantukScore >= KANTUK_THRESHOLD) {
        if (kantukStartTime == 0) kantukStartTime = now;
        if (!alertActive && (now - kantukStartTime >= KANTUK_DURATION_MS)) {
            alertActive = true;
            if (!buzzerMuted) buzzer_set(true);
            ei_printf("ALERT: drowsiness detected! Alarm ON\r\n");
        }
    } else {
        kantukStartTime = 0;
        if (alertActive) {
            alertActive = false;
            buzzer_set(false);
            ei_printf("Alert again. Alarm OFF\r\n");
        }
    }

    // LED shows the state on the board
    indicator_update(alertActive ? 2 : (kantukScore >= KANTUK_THRESHOLD ? 1 : 0));

    // Update the state shown on the web page
    static unsigned long last_frame_ms = 0;
    float fokusScore = 0.0f;
    for (uint16_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        if (strcmp(ei_classifier_inferencing_categories[i], "fokus") == 0) fokusScore = result.classification[i].value;
    }
    // Publish the frame together with its own result, so /jpg, /status and /sample
    // always describe the same image (needed for the test recording on the web page).
    if (xSemaphoreTake(state_mutex, pdMS_TO_TICKS(20)) == pdTRUE) {
        if (pending_jpg_len) {
            memcpy(latest_jpg, pending_jpg, pending_jpg_len);
            latest_jpg_len = pending_jpg_len;
        }
        det_state.brightness = pending_brightness;
        det_state.t_ms = now;
        det_state.fokus = fokusScore;
        det_state.kantuk = kantukScore;
        det_state.dsp_ms = result.timing.dsp;
        det_state.cls_ms = result.timing.classification;
        det_state.frames++;
        if (last_frame_ms) {
            float inst = 1000.0f / (float)max(1UL, now - last_frame_ms);
            det_state.fps = det_state.fps == 0 ? inst : 0.8f * det_state.fps + 0.2f * inst;
        }
        det_state.drowsy_ms = kantukStartTime ? (now - kantukStartTime) : 0;
        det_state.alarm = alertActive;
        xSemaphoreGive(state_mutex);
    }
    last_frame_ms = now;
}

/* Web server --------------------------------------------------------------- */
static esp_err_t index_handler(httpd_req_t *req) {
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, WEB_PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t jpg_handler(httpd_req_t *req) {
    size_t len = 0;
    if (xSemaphoreTake(state_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        len = latest_jpg_len;
        if (len) memcpy(send_jpg, latest_jpg, len);
        xSemaphoreGive(state_mutex);
    }
    if (len == 0) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "No frame yet");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char *)send_jpg, len);
}

static esp_err_t status_handler(httpd_req_t *req) {
    DetectionState s;
    if (xSemaphoreTake(state_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        s = det_state;
        xSemaphoreGive(state_mutex);
    }
    char json[360];
    snprintf(json, sizeof(json),
        "{\"fokus\":%.4f,\"kantuk\":%.4f,\"dsp_ms\":%u,\"cls_ms\":%u,\"frames\":%u,"
        "\"fps\":%.2f,\"drowsy_ms\":%u,\"alarm\":%s,\"muted\":%s,\"brightness\":%u,"
        "\"threshold\":%.2f,\"duration_ms\":%u,\"uptime_s\":%lu,\"has_buzzer\":%s}",
        s.fokus, s.kantuk, (unsigned)s.dsp_ms, (unsigned)s.cls_ms, (unsigned)s.frames,
        s.fps, (unsigned)s.drowsy_ms, s.alarm ? "true" : "false", buzzerMuted ? "true" : "false",
        (unsigned)s.brightness, KANTUK_THRESHOLD, (unsigned)KANTUK_DURATION_MS, millis() / 1000,
        BUZZER_PIN >= 0 ? "true" : "false");
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

// /sample: the last classified frame (JPEG) with its result in response headers.
// Used by the test mode of the web page to record ground truth, image and scores together.
static esp_err_t sample_handler(httpd_req_t *req) {
    size_t len = 0;
    DetectionState s;
    if (xSemaphoreTake(state_mutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        len = latest_jpg_len;
        if (len) memcpy(send_jpg, latest_jpg, len);
        s = det_state;
        xSemaphoreGive(state_mutex);
    }
    if (len == 0) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "No frame yet");
        return ESP_FAIL;
    }
    char h_frame[12], h_fokus[12], h_kantuk[12], h_cls[12], h_dsp[12], h_bri[12], h_alarm[4], h_drowsy[12], h_t[12];
    snprintf(h_frame, sizeof(h_frame), "%u", (unsigned)s.frames);
    snprintf(h_fokus, sizeof(h_fokus), "%.5f", s.fokus);
    snprintf(h_kantuk, sizeof(h_kantuk), "%.5f", s.kantuk);
    snprintf(h_cls, sizeof(h_cls), "%u", (unsigned)s.cls_ms);
    snprintf(h_dsp, sizeof(h_dsp), "%u", (unsigned)s.dsp_ms);
    snprintf(h_bri, sizeof(h_bri), "%u", (unsigned)s.brightness);
    snprintf(h_alarm, sizeof(h_alarm), "%d", s.alarm ? 1 : 0);
    snprintf(h_drowsy, sizeof(h_drowsy), "%u", (unsigned)s.drowsy_ms);
    snprintf(h_t, sizeof(h_t), "%u", (unsigned)s.t_ms);
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame", h_frame);
    httpd_resp_set_hdr(req, "X-Fokus", h_fokus);
    httpd_resp_set_hdr(req, "X-Kantuk", h_kantuk);
    httpd_resp_set_hdr(req, "X-Cls-Ms", h_cls);
    httpd_resp_set_hdr(req, "X-Dsp-Ms", h_dsp);
    httpd_resp_set_hdr(req, "X-Brightness", h_bri);
    httpd_resp_set_hdr(req, "X-Alarm", h_alarm);
    httpd_resp_set_hdr(req, "X-Drowsy-Ms", h_drowsy);
    httpd_resp_set_hdr(req, "X-T-Ms", h_t);
    return httpd_resp_send(req, (const char *)send_jpg, len);
}

static esp_err_t mute_handler(httpd_req_t *req) {
    char q[16] = {0}, v[4] = {0};
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
        httpd_query_key_value(q, "on", v, sizeof(v)) == ESP_OK) {
        buzzerMuted = (v[0] == '1');
        if (buzzerMuted) buzzer_set(false);
        else if (alertActive) buzzer_set(true);
    }
    return status_handler(req);
}

void start_web() {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(WIFI_SSID, WIFI_PASSWORD);
    WiFi.setSleep(false);
    ei_printf("Wi-Fi hotspot \"%s\" ready. Open http://%s\r\n", WIFI_SSID, WiFi.softAPIP().toString().c_str());

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.stack_size = 8192;
    config.lru_purge_enable = true;   // free old sockets when the page polls quickly
    if (httpd_start(&web_server, &config) != ESP_OK) {
        ei_printf("ERR: web server failed to start\r\n");
        return;
    }
    httpd_uri_t uris[] = {
        { .uri = "/",       .method = HTTP_GET, .handler = index_handler,  .user_ctx = nullptr },
        { .uri = "/jpg",    .method = HTTP_GET, .handler = jpg_handler,    .user_ctx = nullptr },
        { .uri = "/status", .method = HTTP_GET, .handler = status_handler, .user_ctx = nullptr },
        { .uri = "/mute",   .method = HTTP_GET, .handler = mute_handler,   .user_ctx = nullptr },
        { .uri = "/sample", .method = HTTP_GET, .handler = sample_handler, .user_ctx = nullptr },
    };
    for (auto &u : uris) httpd_register_uri_handler(web_server, &u);
}

/**
 * @brief   Setup image sensor & start streaming
 *
 * @retval  false if initialisation failed
 */
bool ei_camera_init(void) {

    if (is_initialised) return true;


    //initialize the camera
    esp_err_t err = esp_camera_init(&camera_config);
    if (err != ESP_OK) {
      Serial.printf("Camera init failed with error 0x%x\n", err);
      return false;
    }

    sensor_t * s = esp_camera_sensor_get();
    // initial sensors are flipped vertically and colors are a bit saturated
    if (s->id.PID == OV3660_PID) {
      s->set_vflip(s, 1); // flip it back
      s->set_brightness(s, 1); // up the brightness just a bit
      s->set_saturation(s, 0); // lower the saturation
    }

    s->set_vflip(s, CAMERA_VFLIP);
    s->set_hmirror(s, CAMERA_HMIRROR);

#if defined(CAMERA_MODEL_M5STACK_WIDE)
    s->set_vflip(s, 1);
    s->set_hmirror(s, 1);
#elif defined(CAMERA_MODEL_ESP_EYE)
    s->set_vflip(s, 1);
    s->set_hmirror(s, 1);
    s->set_awb_gain(s, 1);
#endif

    is_initialised = true;
    return true;
}

/**
 * @brief      Stop streaming of sensor data
 */
void ei_camera_deinit(void) {

    //deinitialize the camera
    esp_err_t err = esp_camera_deinit();

    if (err != ESP_OK)
    {
        ei_printf("Camera deinit failed\n");
        return;
    }

    is_initialised = false;
    return;
}


/**
 * @brief      Capture, rescale and crop image
 *
 * @param[in]  img_width     width of output image
 * @param[in]  img_height    height of output image
 * @param[in]  out_buf       pointer to store output image, NULL may be used
 *                           if ei_camera_frame_buffer is to be used for capture and resize/cropping.
 *
 * @retval     false if not initialised, image captured, rescaled or cropped failed
 *
 */
bool ei_camera_capture(uint32_t img_width, uint32_t img_height, uint8_t *out_buf) {
    bool do_resize = false;

    if (!is_initialised) {
        ei_printf("ERR: Camera is not initialized\r\n");
        return false;
    }

    camera_fb_t *fb = esp_camera_fb_get();

    if (!fb) {
        ei_printf("Camera capture failed\n");
        return false;
    }

   // keep a copy of the JPEG frame; it is published with its result after classification
   if (pending_jpg && fb->len <= JPG_MAX_BYTES) {
       memcpy(pending_jpg, fb->buf, fb->len);
       pending_jpg_len = fb->len;
   } else {
       pending_jpg_len = 0;
   }

   bool converted = fmt2rgb888(fb->buf, fb->len, PIXFORMAT_JPEG, snapshot_buf);

   esp_camera_fb_return(fb);

   if(!converted){
       ei_printf("Conversion failed\n");
       return false;
   }

    // Debug: mean frame brightness. This value must change
    // when the lens is covered or the face moves (input check, Section III.D).
    {
        uint32_t sum = 0;
        const uint32_t n = EI_CAMERA_RAW_FRAME_BUFFER_COLS * EI_CAMERA_RAW_FRAME_BUFFER_ROWS * 3;
        for (uint32_t i = 0; i < n; i += 3 * 16) sum += snapshot_buf[i];
        pending_brightness = sum / (n / (3 * 16));
        ei_printf("Mean brightness: %u\r\n", (unsigned)pending_brightness);
    }

    if ((img_width != EI_CAMERA_RAW_FRAME_BUFFER_COLS)
        || (img_height != EI_CAMERA_RAW_FRAME_BUFFER_ROWS)) {
        do_resize = true;
    }

    if (do_resize) {
        ei::image::processing::crop_and_interpolate_rgb888(
        out_buf,
        EI_CAMERA_RAW_FRAME_BUFFER_COLS,
        EI_CAMERA_RAW_FRAME_BUFFER_ROWS,
        out_buf,
        img_width,
        img_height);
    }


    return true;
}

static int ei_camera_get_data(size_t offset, size_t length, float *out_ptr)
{
    // we already have a RGB888 buffer, so recalculate offset into pixel index
    size_t pixel_ix = offset * 3;
    size_t pixels_left = length;
    size_t out_ptr_ix = 0;

    while (pixels_left != 0) {
        // Swap BGR to RGB here
        // due to https://github.com/espressif/esp32-camera/issues/379
        out_ptr[out_ptr_ix] = (snapshot_buf[pixel_ix + 2] << 16) + (snapshot_buf[pixel_ix + 1] << 8) + snapshot_buf[pixel_ix];

        // go to the next pixel
        out_ptr_ix++;
        pixel_ix+=3;
        pixels_left--;
    }
    // and done!
    return 0;
}

#if !defined(EI_CLASSIFIER_SENSOR) || EI_CLASSIFIER_SENSOR != EI_CLASSIFIER_SENSOR_CAMERA
#error "Invalid model for current sensor"
#endif