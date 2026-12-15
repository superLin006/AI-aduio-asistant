// 最小 C API 集成示例：创建 KeywordSpotter -> 喂 WAV -> 打印检出。
// 编译（板端或交叉编译）:
//   gcc kws_c_api_example.c -I include -L lib -lsherpa-onnx-c-api
//       -Wl,-rpath,'$ORIGIN/../lib' -o kws_api_demo
// 运行:
//   LD_LIBRARY_PATH=../lib ./kws_api_demo --provider cpu
//       --model-dir ../models/onnx --keywords ../keywords_xiaohui.txt
//       --wav ../wavs/wake/xiaoxiao_1.wav

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sherpa-onnx/c-api/c-api.h"

static float *load_wav(const char *path, int32_t *n) {
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  unsigned char h[12];
  if (fread(h, 1, 12, f) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
    fclose(f);
    return NULL;
  }
  int16_t ch = 1;
  long off = -1;
  uint32_t len = 0;
  while (1) {
    unsigned char c[8];
    if (fread(c, 1, 8, f) != 8) break;
    uint32_t sz = (uint32_t)c[4] | ((uint32_t)c[5] << 8) |
                  ((uint32_t)c[6] << 16) | ((uint32_t)c[7] << 24);
    if (!memcmp(c, "fmt ", 4)) {
      unsigned char fmt[16];
      if (sz < 16 || fread(fmt, 1, 16, f) != 16) break;
      ch = (int16_t)(fmt[2] | (fmt[3] << 8));
      if (sz > 16) fseek(f, (long)(sz - 16), SEEK_CUR);
    } else if (!memcmp(c, "data", 4)) {
      off = ftell(f);
      len = sz;
      break;
    } else {
      fseek(f, (long)((sz + 1) & ~1u), SEEK_CUR);
    }
  }
  if (off < 0 || ch < 1 || ch > 8) {
    fclose(f);
    return NULL;
  }
  int32_t frames = (int32_t)(len / (2 * ch));
  int16_t *pcm = malloc((size_t)frames * ch * 2);
  float *out = malloc((size_t)frames * sizeof(float));
  fseek(f, off, SEEK_SET);
  size_t got = fread(pcm, 2, (size_t)frames * ch, f);
  fclose(f);
  if (got != (size_t)frames * ch) {
    free(pcm);
    free(out);
    return NULL;
  }
  for (int32_t i = 0; i < frames; ++i) {
    int32_t acc = 0;
    for (int c = 0; c < ch; ++c) acc += pcm[i * ch + c];
    out[i] = (float)acc / ch / 32768.0f;
  }
  free(pcm);
  *n = frames;
  return out;
}

int main(int argc, char **argv) {
  const char *provider = "cpu", *model_dir = "models/onnx";
  const char *keywords = "keywords_xiaohui.txt", *wav = "wavs/wake/xiaoxiao_1.wav";
  for (int i = 1; i < argc; ++i) {
    if (!strcmp(argv[i], "--provider") && i + 1 < argc) provider = argv[++i];
    else if (!strcmp(argv[i], "--model-dir") && i + 1 < argc) model_dir = argv[++i];
    else if (!strcmp(argv[i], "--keywords") && i + 1 < argc) keywords = argv[++i];
    else if (!strcmp(argv[i], "--wav") && i + 1 < argc) wav = argv[++i];
  }

  char enc[512], dec[512], joi[512], tok[512];
  if (!strcmp(provider, "rknn")) {
    snprintf(enc, sizeof(enc), "%s/encoder.rknn", model_dir);
    snprintf(dec, sizeof(dec), "%s/decoder.rknn", model_dir);
    snprintf(joi, sizeof(joi), "%s/joiner.rknn", model_dir);
  } else {
    snprintf(enc, sizeof(enc), "%s/encoder.int8.onnx", model_dir);
    snprintf(dec, sizeof(dec), "%s/decoder.onnx", model_dir);
    snprintf(joi, sizeof(joi), "%s/joiner.int8.onnx", model_dir);
  }
  snprintf(tok, sizeof(tok), "%s/tokens.txt", model_dir);

  int32_t n = 0;
  float *samples = load_wav(wav, &n);
  if (!samples) {
    fprintf(stderr, "读取 WAV 失败: %s\n", wav);
    return 1;
  }

  SherpaOnnxKeywordSpotterConfig cfg;
  memset(&cfg, 0, sizeof(cfg));
  cfg.feat_config.sample_rate = 16000;
  cfg.feat_config.feature_dim = 80;
  cfg.model_config.transducer.encoder = enc;
  cfg.model_config.transducer.decoder = dec;
  cfg.model_config.transducer.joiner = joi;
  cfg.model_config.tokens = tok;
  cfg.model_config.num_threads = 1;
  cfg.model_config.provider = provider;
  cfg.keywords_file = keywords;
  cfg.keywords_score = 1.0f;
  cfg.keywords_threshold = 0.25f;
  cfg.num_trailing_blanks = 2;
  cfg.max_active_paths = 4;

  const SherpaOnnxKeywordSpotter *kws = SherpaOnnxCreateKeywordSpotter(&cfg);
  if (!kws) {
    fprintf(stderr, "创建 KeywordSpotter 失败\n");
    return 1;
  }
  const SherpaOnnxOnlineStream *stream = SherpaOnnxCreateKeywordStream(kws);
  int hits = 0;
  for (int32_t off = 0; off < n; off += 1600) {
    int32_t m = n - off < 1600 ? n - off : 1600;
    SherpaOnnxOnlineStreamAcceptWaveform(stream, 16000, samples + off, m);
    while (SherpaOnnxIsKeywordStreamReady(kws, stream)) {
      SherpaOnnxDecodeKeywordStream(kws, stream);
      const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
      if (r && r->keyword && r->keyword[0]) {
        printf("DETECT %s at %.2fs\n", r->keyword, (double)(off + m) / 16000.0);
        ++hits;
        SherpaOnnxResetKeywordStream(kws, stream);
      }
      if (r) SherpaOnnxDestroyKeywordResult(r);
    }
  }
  printf("done provider=%s hits=%d\n", provider, hits);
  SherpaOnnxDestroyOnlineStream(stream);
  SherpaOnnxDestroyKeywordSpotter(kws);
  free(samples);
  return hits > 0 ? 0 : 3;
}
