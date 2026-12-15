// 小慧语音唤醒 Demo（RK3588 / RK3576）
//
// 麦克风/WAV 16 kHz PCM -> sherpa-onnx Zipformer KWS -> 检出“小慧”
// provider=cpu  使用 ONNX Runtime（默认，延迟最低）
// provider=rknn 使用板载 RKNPU（RKNN 模型）
//
// 用法:
//   kws_demo --provider cpu --model-dir models/onnx --wav wavs/wake/xiaoxiao_1.wav
//   kws_demo --provider rknn --model-dir models/rknn --wav wavs/wake/xiaoxiao_1.wav
//   arecord -D plughw:2,0 -f S16_LE -r 16000 -c 1 -t raw | kws_demo --stdin ...

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "sherpa-onnx/c-api/c-api.h"

static double now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

static int join_path(char *out, size_t n, const char *dir, const char *name) {
  int r = snprintf(out, n, "%s/%s", dir, name);
  return r > 0 && (size_t)r < n;
}

static int file_exists(const char *p) {
  FILE *f = fopen(p, "rb");
  if (!f) return 0;
  fclose(f);
  return 1;
}

static float apply_gain(float x, float gain) {
  x *= gain;
  if (x > 1.0f) return 1.0f;
  if (x < -1.0f) return -1.0f;
  return x;
}

// 读取 16-bit PCM WAV；多声道取均值，不做重采样。
static float *read_wav(const char *path, int32_t *n_samples, int32_t *sample_rate) {
  FILE *f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "无法打开 WAV: %s\n", path);
    return NULL;
  }
  unsigned char hdr[12];
  if (fread(hdr, 1, 12, f) != 12 || memcmp(hdr, "RIFF", 4) != 0 ||
      memcmp(hdr + 8, "WAVE", 4) != 0) {
    fprintf(stderr, "不是 WAV 文件: %s\n", path);
    fclose(f);
    return NULL;
  }

  int16_t channels = 1, bits = 16;
  int32_t rate = 16000;
  long data_off = -1;
  uint32_t data_len = 0;
  while (1) {
    unsigned char ch[8];
    if (fread(ch, 1, 8, f) != 8) break;
    uint32_t sz = (uint32_t)ch[4] | ((uint32_t)ch[5] << 8) |
                  ((uint32_t)ch[6] << 16) | ((uint32_t)ch[7] << 24);
    if (memcmp(ch, "fmt ", 4) == 0) {
      unsigned char fmt[16];
      if (sz < 16 || fread(fmt, 1, 16, f) != 16) break;
      channels = (int16_t)(fmt[2] | (fmt[3] << 8));
      rate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | ((int32_t)fmt[7] << 24);
      bits = (int16_t)(fmt[14] | (fmt[15] << 8));
      if (sz > 16) fseek(f, (long)(sz - 16), SEEK_CUR);
    } else if (memcmp(ch, "data", 4) == 0) {
      data_off = ftell(f);
      data_len = sz;
      break;
    } else {
      fseek(f, (long)((sz + 1) & ~1u), SEEK_CUR);
    }
  }
  if (data_off < 0 || bits != 16 || channels < 1 || channels > 8) {
    fprintf(stderr, "不支持的 WAV: bits=%d channels=%d\n", bits, channels);
    fclose(f);
    return NULL;
  }
  if (rate != 16000) {
    fprintf(stderr, "WAV 采样率必须是 16000，实际 %d: %s\n", rate, path);
    fclose(f);
    return NULL;
  }

  int32_t frames = (int32_t)(data_len / (2 * channels));
  int16_t *pcm = (int16_t *)malloc((size_t)frames * channels * sizeof(int16_t));
  float *out = (float *)malloc((size_t)frames * sizeof(float));
  if (!pcm || !out) {
    fprintf(stderr, "内存不足\n");
    free(pcm);
    free(out);
    fclose(f);
    return NULL;
  }
  fseek(f, data_off, SEEK_SET);
  size_t got = fread(pcm, sizeof(int16_t), (size_t)frames * channels, f);
  fclose(f);
  if (got != (size_t)frames * channels) {
    fprintf(stderr, "WAV 数据不完整: %s\n", path);
    free(pcm);
    free(out);
    return NULL;
  }
  for (int32_t i = 0; i < frames; ++i) {
    int32_t acc = 0;
    for (int c = 0; c < channels; ++c) acc += pcm[i * channels + c];
    out[i] = (float)acc / channels / 32768.0f;
  }
  free(pcm);
  *n_samples = frames;
  *sample_rate = rate;
  return out;
}

static void usage(const char *argv0) {
  fprintf(stderr,
          "用法: %s [选项]\n"
          "  --provider cpu|rknn     推理后端（默认 cpu）\n"
          "  --model-dir DIR         模型目录（cpu 默认 models/onnx，rknn 默认 models/rknn）\n"
          "  --keywords FILE         唤醒词文件（默认 keywords_xiaohui.txt）\n"
          "  --wav FILE              离线 WAV（16 kHz / 16-bit）\n"
          "  --stdin                 从标准输入读 16 kHz s16le 裸 PCM\n"
          "  --chunk-ms N            每次送入的音频长度，默认 100 ms\n"
          "  --threads N             cpu 默认 2；rknn 默认 1（auto core）\n"
          "  --realtime              WAV 模式按实时速度送音\n"
          "  --score F               关键词加分，默认 1.0\n"
          "  --threshold F           唤醒阈值，默认 0.25\n"
          "  --gain-db DB            输入固定增益（dB），默认 0；麦克风偏轻时先试 20\n"
          "  --trailing-blanks N     尾部 blank 数，默认 2\n"
          "  --max-active-paths N    搜索路径数，默认 4\n"
          "  --debug                 打印 sherpa 模型调试信息\n"
          "  --require-detect        未检出时返回码 3\n",
          argv0);
}

int main(int argc, char **argv) {
  const char *provider = "cpu";
  const char *model_dir = NULL;
  const char *keywords = "keywords_xiaohui.txt";
  const char *wav = NULL;
  int use_stdin = 0, realtime = 0, debug = 0, require_detect = 0;
  int chunk_ms = 100, threads = -999;
  float score = 1.0f, threshold = 0.25f, gain_db = 0.0f;
  int trailing_blanks = 2, max_active_paths = 4;

  for (int i = 1; i < argc; ++i) {
    const char *a = argv[i];
    if (!strcmp(a, "--provider") && i + 1 < argc) provider = argv[++i];
    else if (!strcmp(a, "--model-dir") && i + 1 < argc) model_dir = argv[++i];
    else if (!strcmp(a, "--keywords") && i + 1 < argc) keywords = argv[++i];
    else if (!strcmp(a, "--wav") && i + 1 < argc) wav = argv[++i];
    else if (!strcmp(a, "--stdin")) use_stdin = 1;
    else if (!strcmp(a, "--chunk-ms") && i + 1 < argc) chunk_ms = atoi(argv[++i]);
    else if (!strcmp(a, "--threads") && i + 1 < argc) threads = atoi(argv[++i]);
    else if (!strcmp(a, "--realtime")) realtime = 1;
    else if (!strcmp(a, "--score") && i + 1 < argc) score = (float)atof(argv[++i]);
    else if (!strcmp(a, "--threshold") && i + 1 < argc) threshold = (float)atof(argv[++i]);
    else if (!strcmp(a, "--gain-db") && i + 1 < argc) gain_db = (float)atof(argv[++i]);
    else if (!strcmp(a, "--trailing-blanks") && i + 1 < argc) trailing_blanks = atoi(argv[++i]);
    else if (!strcmp(a, "--max-active-paths") && i + 1 < argc) max_active_paths = atoi(argv[++i]);
    else if (!strcmp(a, "--debug")) debug = 1;
    else if (!strcmp(a, "--require-detect")) require_detect = 1;
    else if (!strcmp(a, "-h") || !strcmp(a, "--help")) { usage(argv[0]); return 0; }
    else {
      fprintf(stderr, "未知参数: %s\n", a);
      usage(argv[0]);
      return 2;
    }
  }
  if (chunk_ms < 10 || chunk_ms > 1000) {
    fprintf(stderr, "--chunk-ms 需在 10..1000 之间\n");
    return 2;
  }
  if (gain_db < 0.0f || gain_db > 40.0f) {
    fprintf(stderr, "--gain-db 需在 0..40 之间\n");
    return 2;
  }
  const float gain_lin = powf(10.0f, gain_db / 20.0f);
  if (!use_stdin && !wav) {
    fprintf(stderr, "需要 --wav 或 --stdin\n");
    usage(argv[0]);
    return 2;
  }
  if (strcmp(provider, "cpu") != 0 && strcmp(provider, "rknn") != 0) {
    fprintf(stderr, "--provider 只支持 cpu 或 rknn\n");
    return 2;
  }
  if (threads == -999) threads = strcmp(provider, "rknn") == 0 ? 1 : 2;
  if (strcmp(provider, "rknn") == 0) {
    int valid = threads == 1 || threads == 0 || threads == -1 || threads == -2 ||
                threads == -3 || threads == -4;
    if (!valid) {
      fprintf(stderr, "rknn 的 --threads 取值为 1/0/-1/-2/-3/-4，已改用 1 (auto)\n");
      threads = 1;
    }
  }
  if (!model_dir) model_dir = strcmp(provider, "rknn") == 0 ? "models/rknn" : "models/onnx";

  char enc[1024], dec[1024], joi[1024], tok[1024];
  int ok = 1;
  if (strcmp(provider, "rknn") == 0) {
    ok &= join_path(enc, sizeof(enc), model_dir, "encoder.rknn");
    ok &= join_path(dec, sizeof(dec), model_dir, "decoder.rknn");
    ok &= join_path(joi, sizeof(joi), model_dir, "joiner.rknn");
  } else {
    ok &= join_path(enc, sizeof(enc), model_dir, "encoder.int8.onnx");
    ok &= join_path(dec, sizeof(dec), model_dir, "decoder.onnx");
    ok &= join_path(joi, sizeof(joi), model_dir, "joiner.int8.onnx");
  }
  ok &= join_path(tok, sizeof(tok), model_dir, "tokens.txt");
  if (!ok) {
    fprintf(stderr, "模型路径过长\n");
    return 2;
  }
  const char *files[] = {enc, dec, joi, tok, keywords};
  for (size_t i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
    if (!file_exists(files[i])) {
      fprintf(stderr, "缺少文件: %s\n", files[i]);
      return 2;
    }
  }

  float *samples = NULL;
  int32_t n_samples = 0, sample_rate = 16000;
  if (!use_stdin) {
    samples = read_wav(wav, &n_samples, &sample_rate);
    if (!samples) return 1;
  }

  SherpaOnnxKeywordSpotterConfig config;
  memset(&config, 0, sizeof(config));
  config.feat_config.sample_rate = 16000;
  config.feat_config.feature_dim = 80;
  config.model_config.transducer.encoder = enc;
  config.model_config.transducer.decoder = dec;
  config.model_config.transducer.joiner = joi;
  config.model_config.tokens = tok;
  config.model_config.num_threads = threads;
  config.model_config.provider = provider;
  config.model_config.debug = debug;
  config.keywords_file = keywords;
  config.keywords_score = score;
  config.keywords_threshold = threshold;
  config.num_trailing_blanks = trailing_blanks;
  config.max_active_paths = max_active_paths;

  double t_init = now_ms();
  const SherpaOnnxKeywordSpotter *kws = SherpaOnnxCreateKeywordSpotter(&config);
  if (!kws) {
    fprintf(stderr, "创建 KeywordSpotter 失败\n");
    free(samples);
    return 1;
  }
  const SherpaOnnxOnlineStream *stream = SherpaOnnxCreateKeywordStream(kws);
  if (!stream) {
    fprintf(stderr, "创建 KeywordStream 失败\n");
    SherpaOnnxDestroyKeywordSpotter(kws);
    free(samples);
    return 1;
  }
  double init_ms = now_ms() - t_init;

  const int32_t chunk_samples = 16000 * chunk_ms / 1000;
  const int32_t chunk_bytes = chunk_samples * 2;
  unsigned char *raw = (unsigned char *)malloc((size_t)chunk_bytes);
  float *buf = (float *)malloc((size_t)chunk_samples * sizeof(float));
  if (!raw || !buf) {
    fprintf(stderr, "内存不足\n");
    return 1;
  }
  setvbuf(stdout, NULL, _IOLBF, 0);

  printf("READY provider=%s model_dir=%s keywords=%s threads=%d gain_db=%.1f init_ms=%.1f mode=%s\n",
         provider, model_dir, keywords, threads, gain_db, init_ms, use_stdin ? "stdin" : "wav");

  int detections = 0, decode_calls = 0;
  double decode_total = 0, decode_max = 0;
  double audio_sec = 0;
  double t0 = now_ms();
  int done = 0;

  while (use_stdin && !done) {
    size_t got = 0;
    while (got < (size_t)chunk_bytes) {
      ssize_t r = read(STDIN_FILENO, raw + got, (size_t)chunk_bytes - got);
      if (r < 0) {
        if (errno == EINTR) continue;
        fprintf(stderr, "读标准输入失败: %s\n", strerror(errno));
        done = 1;
        break;
      }
      if (r == 0) { done = 1; break; }
      got += (size_t)r;
    }
    if (got < 2) break;
    int32_t n = (int32_t)(got / 2);
    const int16_t *p = (const int16_t *)raw;
    for (int32_t i = 0; i < n; ++i) buf[i] = apply_gain(p[i] / 32768.0f, gain_lin);
    audio_sec += (double)n / 16000.0;

    SherpaOnnxOnlineStreamAcceptWaveform(stream, 16000, buf, n);
    while (SherpaOnnxIsKeywordStreamReady(kws, stream)) {
      double d0 = now_ms();
      SherpaOnnxDecodeKeywordStream(kws, stream);
      double dt = now_ms() - d0;
      decode_total += dt;
      ++decode_calls;
      if (dt > decode_max) decode_max = dt;
      const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
      if (r && r->keyword && r->keyword[0] != '\0') {
        ++detections;
        printf("DETECT keyword=%s at=%.2fs json=%s\n", r->keyword, audio_sec,
               r->json ? r->json : "");
        SherpaOnnxResetKeywordStream(kws, stream);
      }
      if (r) SherpaOnnxDestroyKeywordResult(r);
    }
    if (realtime) usleep((useconds_t)chunk_ms * 1000);
  }

  if (!use_stdin) {
    audio_sec = (double)n_samples / 16000.0;
    for (int32_t off = 0; off < n_samples; off += chunk_samples) {
      int32_t n = n_samples - off < chunk_samples ? n_samples - off : chunk_samples;
      for (int32_t i = 0; i < n; ++i) buf[i] = apply_gain(samples[off + i], gain_lin);
      SherpaOnnxOnlineStreamAcceptWaveform(stream, 16000, buf, n);
      while (SherpaOnnxIsKeywordStreamReady(kws, stream)) {
        double d0 = now_ms();
        SherpaOnnxDecodeKeywordStream(kws, stream);
        double dt = now_ms() - d0;
        decode_total += dt;
        ++decode_calls;
        if (dt > decode_max) decode_max = dt;
        const SherpaOnnxKeywordResult *r = SherpaOnnxGetKeywordResult(kws, stream);
        if (r && r->keyword && r->keyword[0] != '\0') {
          ++detections;
          double at = (double)(off + n) / 16000.0;
          printf("DETECT keyword=%s at=%.2fs json=%s\n", r->keyword, at,
                 r->json ? r->json : "");
          SherpaOnnxResetKeywordStream(kws, stream);
        }
        if (r) SherpaOnnxDestroyKeywordResult(r);
      }
      if (realtime) usleep((useconds_t)chunk_ms * 1000);
    }
  }

  double elapsed = now_ms() - t0;
  printf("SUMMARY provider=%s mode=%s wav=%s gain_db=%.1f dur_s=%.2f detections=%d elapsed_ms=%.1f "
         "rtf=%.4f decode_calls=%d decode_avg_ms=%.2f decode_max_ms=%.2f\n",
         provider, use_stdin ? "stdin" : "wav", wav ? wav : "-", gain_db, audio_sec, detections,
         elapsed, audio_sec > 0 ? elapsed / (audio_sec * 1000.0) : 0.0, decode_calls,
         decode_calls ? decode_total / decode_calls : 0.0, decode_max);

  free(raw);
  free(buf);
  free(samples);
  SherpaOnnxDestroyOnlineStream(stream);
  SherpaOnnxDestroyKeywordSpotter(kws);
  if (require_detect && detections == 0) return 3;
  return 0;
}
