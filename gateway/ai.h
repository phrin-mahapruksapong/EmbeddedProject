// =====================================================================
//  ai.h – feature extraction + classifier (E7: runs on the ESP32-S3)
//
//  Two model back-ends, chosen at compile time:
//   1) Edge Impulse: if the Edge Impulse Arduino library exported for this
//      project is installed (header <stove_guard_inferencing.h>), it is used.
//      Name your Edge Impulse project "stove_guard" or change EI_HEADER below.
//   2) Built-in MLP: weights in model_weights.h, produced by
//      tools/train_starter_model.py. Works with no extra library.
//
//  The features MUST match tools/stoveguard_features.py.
// =====================================================================
#pragma once
#include <math.h>
#include "gw_types.h"
#include "model_weights.h"

#if __has_include(<stove_guard_inferencing.h>)
  #include <stove_guard_inferencing.h>
  #define USE_EDGE_IMPULSE 1
#else
  #define USE_EDGE_IMPULSE 0
#endif

static_assert(MODEL_WINDOW == WINDOW, "model window and ring window differ");

// ---------------------------------------------------------------- per-second row
// i = index of this row since the ring was reset (0, 1, 2, ...)
inline void pushFeatureRow(FeatureRing &r, float pan, float room, bool flame, float idleMin, float mq2Ratio) {
  uint32_t i = r.total;
  uint32_t j = (i >= SLOPE_LAG) ? i - SLOPE_LAG : 0;
  float dtMin = (i - j) / 60.0f;
  if (dtMin < 1.0f / 60.0f) dtMin = 1.0f / 60.0f;
  float panJ = (i == j) ? pan : r.pan[j % WINDOW];
  float slope = (pan - panJ) / dtMin;

  float *row = r.row[r.head];
  row[0] = pan;
  row[1] = slope;
  row[2] = pan - room;
  row[3] = flame ? 1.0f : 0.0f;
  row[4] = idleMin > IDLE_CAP_MIN ? IDLE_CAP_MIN : idleMin;
  row[5] = mq2Ratio;
  r.pan[i % WINDOW] = pan;
  r.head = (r.head + 1) % WINDOW;
  r.total++;
}

// 30 statistics: for each axis -> mean, min, max, std, delta(last - first)
inline void windowStats(const FeatureRing &r, float out[N_AXES * 5]) {
  for (int a = 0; a < N_AXES; a++) {
    double sum = 0;
    float mn = 1e30f, mx = -1e30f;
    for (int k = 0; k < WINDOW; k++) {
      float v = r.at(k)[a];
      sum += v;
      if (v < mn) mn = v;
      if (v > mx) mx = v;
    }
    float mean = sum / WINDOW;
    double var = 0;
    for (int k = 0; k < WINDOW; k++) { float d = r.at(k)[a] - mean; var += d * d; }
    out[a * 5 + 0] = mean;
    out[a * 5 + 1] = mn;
    out[a * 5 + 2] = mx;
    out[a * 5 + 3] = sqrtf(var / WINDOW);
    out[a * 5 + 4] = r.at(WINDOW - 1)[a] - r.at(0)[a];
  }
}

// ---------------------------------------------------------------- built-in MLP
inline void mlpPredict(const float *x, float prob[3]) {
  float xn[MODEL_N_IN];
  for (int i = 0; i < MODEL_N_IN; i++) xn[i] = (x[i] - MODEL_MU[i]) / MODEL_SD[i];
  float h[MODEL_N_HIDDEN];
  for (int j = 0; j < MODEL_N_HIDDEN; j++) {
    float s = MODEL_B1[j];
    for (int i = 0; i < MODEL_N_IN; i++) s += xn[i] * MODEL_W1[i * MODEL_N_HIDDEN + j];
    h[j] = s > 0 ? s : 0;                         // ReLU
  }
  float o[3], mx = -1e30f;
  for (int k = 0; k < 3; k++) {
    float s = MODEL_B2[k];
    for (int j = 0; j < MODEL_N_HIDDEN; j++) s += h[j] * MODEL_W2[j * 3 + k];
    o[k] = s;
    if (s > mx) mx = s;
  }
  float z = 0;
  for (int k = 0; k < 3; k++) { o[k] = expf(o[k] - mx); z += o[k]; }
  for (int k = 0; k < 3; k++) prob[k] = o[k] / z;  // softmax
}

// Run at boot: C output must equal the Python output stored in model_weights.h
inline bool modelSelfTest() {
  float p[3];
  mlpPredict(MODEL_TEST_X, p);
  float err = 0;
  for (int k = 0; k < 3; k++) err = fmaxf(err, fabsf(p[k] - MODEL_TEST_P[k]));
  Serial.printf("[ai] self-test C=[%.4f %.4f %.4f] python=[%.4f %.4f %.4f] -> %s\n",
                p[0], p[1], p[2], MODEL_TEST_P[0], MODEL_TEST_P[1], MODEL_TEST_P[2],
                err < 1e-3f ? "PASS" : "FAIL");
  return err < 1e-3f;
}

#if USE_EDGE_IMPULSE
// Edge Impulse gets the raw per-second rows (it computes its own features)
static float eiBuf[WINDOW * N_AXES];
static const FeatureRing *eiRing = nullptr;
static int eiGetData(size_t offset, size_t length, float *out) {
  memcpy(out, eiBuf + offset, length * sizeof(float));
  return 0;
}
#endif

// prob[] order is always SAFE, WATCH, DANGER.  Returns inference time in microseconds.
inline uint32_t classify(const FeatureRing &r, float prob[3]) {
  uint32_t t0 = micros();
#if USE_EDGE_IMPULSE
  for (int k = 0; k < WINDOW; k++) memcpy(&eiBuf[k * N_AXES], r.at(k), N_AXES * sizeof(float));
  signal_t sig;
  sig.total_length = EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE;
  sig.get_data = &eiGetData;
  ei_impulse_result_t res = {0};
  prob[0] = prob[1] = prob[2] = 0;
  if (run_classifier(&sig, &res, false) == EI_IMPULSE_OK) {
    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
      const char *l = res.classification[i].label;
      float v = res.classification[i].value;
      if (!strcmp(l, "SAFE")) prob[0] = v;
      else if (!strcmp(l, "WATCH")) prob[1] = v;
      else if (!strcmp(l, "DANGER")) prob[2] = v;
    }
  }
#else
  float x[N_AXES * 5];
  windowStats(r, x);
  mlpPredict(x, prob);
#endif
  return micros() - t0;
}

inline const char *modelName() {
#if USE_EDGE_IMPULSE
  return "Edge Impulse";
#else
  return MODEL_INFO;
#endif
}
