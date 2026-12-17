// BM1684X 关键词触发 Demo / 接入示例（CPU 推理）
//
// 演示应用侧如何用 KeywordDetector SDK：
//   1. 选择模型目录，构造 DetectorConfig
//   2. 通过 RegisterKeyword(id, tokens @显示名, 回调) 注册关键词和对应业务代码
//   3. Start() 后持续喂 16 kHz PCM，命中时回调里打印关键词并执行业务动作
//
// 构建:
//   sh build.sh
// 运行:
//   ./bin/keyword_demo --model-dir models/onnx --wav wavs/keywords/light_on/xiaoxiao_1.wav
//   arecord -D plughw:0,0 -f S16_LE -r 16000 -c 1 -t raw |
//     ./bin/keyword_demo --model-dir models/onnx --stdin

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "keyword_detector.h"

namespace {

double NowMs() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000.0 + ts.tv_nsec / 1e6;
}

struct DemoState {
  int detections = 0;
  std::string hits;

  void Handle(const bm_kws::KeywordEvent &event, const char *action) {
    ++detections;
    if (!hits.empty()) hits += ",";
    hits += event.id;
    std::printf("[DETECT] id=%s keyword=%s at=%.2fs start=%.2fs\n",
                event.id.c_str(), event.keyword.c_str(), event.time_seconds,
                event.start_time_seconds);
    std::printf("[ACTION] id=%s -> %s\n", event.id.c_str(), action);
    std::fflush(stdout);
  }
};

constexpr size_t kKeywordCount = 4;

void Usage(const char *argv0) {
  std::fprintf(stderr,
               "用法: %s [选项]\n"
               "  --model-dir DIR        模型目录（默认 models/onnx）\n"
               "  --wav FILE             离线 16 kHz / 16-bit WAV\n"
               "  --stdin                从标准输入读 16 kHz s16le 裸 PCM\n"
               "  --threads N            CPU 线程数，默认 2\n"
               "  --chunk-ms N           每次送检音频长度，默认 100 ms\n"
               "  --score F              关键词加分，默认 1.0\n"
               "  --threshold F          唤醒阈值，默认 0.25\n"
               "  --gain-db DB           输入固定增益（0..40 dB），默认 0\n"
               "  --trailing-blanks N    尾部 blank 数，默认 2\n"
               "  --max-active-paths N   搜索路径数，默认 4\n"
               "  --realtime             WAV 模式按实时速度送音\n"
               "  --require-detect       未检出任何关键词时返回码 3\n"
               "  --debug                打印 sherpa 调试信息\n"
               "  -h, --help             显示本帮助\n",
               argv0);
}

// 读取 16-bit PCM WAV；多声道取均值，不做重采样。
float *ReadWav(const char *path, int32_t *n_samples) {
  FILE *f = std::fopen(path, "rb");
  if (!f) {
    std::fprintf(stderr, "无法打开 WAV: %s\n", path);
    return nullptr;
  }
  unsigned char hdr[12];
  if (std::fread(hdr, 1, 12, f) != 12 || std::memcmp(hdr, "RIFF", 4) != 0 ||
      std::memcmp(hdr + 8, "WAVE", 4) != 0) {
    std::fprintf(stderr, "不是 WAV 文件: %s\n", path);
    std::fclose(f);
    return nullptr;
  }

  int16_t channels = 1;
  int16_t bits = 16;
  int32_t rate = 0;
  long data_off = -1;
  uint32_t data_len = 0;
  while (true) {
    unsigned char ch[8];
    if (std::fread(ch, 1, 8, f) != 8) break;
    uint32_t sz = static_cast<uint32_t>(ch[4]) |
                  (static_cast<uint32_t>(ch[5]) << 8) |
                  (static_cast<uint32_t>(ch[6]) << 16) |
                  (static_cast<uint32_t>(ch[7]) << 24);
    if (std::memcmp(ch, "fmt ", 4) == 0) {
      unsigned char fmt[16];
      if (sz < 16 || std::fread(fmt, 1, 16, f) != 16) break;
      channels = static_cast<int16_t>(fmt[2] | (fmt[3] << 8));
      rate = fmt[4] | (fmt[5] << 8) | (fmt[6] << 16) | (fmt[7] << 24);
      bits = static_cast<int16_t>(fmt[14] | (fmt[15] << 8));
      if (sz > 16) std::fseek(f, static_cast<long>(sz - 16), SEEK_CUR);
    } else if (std::memcmp(ch, "data", 4) == 0) {
      data_off = std::ftell(f);
      data_len = sz;
      break;
    } else {
      std::fseek(f, static_cast<long>((sz + 1) & ~1u), SEEK_CUR);
    }
  }
  if (data_off < 0 || bits != 16 || channels < 1 || channels > 8) {
    std::fprintf(stderr, "不支持的 WAV: bits=%d channels=%d\n", bits, channels);
    std::fclose(f);
    return nullptr;
  }
  if (rate != 16000) {
    std::fprintf(stderr, "WAV 采样率必须是 16000，实际 %d: %s\n", rate, path);
    std::fclose(f);
    return nullptr;
  }

  int32_t frames = static_cast<int32_t>(data_len / (2 * channels));
  int16_t *pcm = static_cast<int16_t *>(
      std::malloc(static_cast<size_t>(frames) * channels * sizeof(int16_t)));
  float *out =
      static_cast<float *>(std::malloc(static_cast<size_t>(frames) * sizeof(float)));
  if (!pcm || !out) {
    std::fprintf(stderr, "内存不足\n");
    std::free(pcm);
    std::free(out);
    std::fclose(f);
    return nullptr;
  }
  std::fseek(f, data_off, SEEK_SET);
  size_t got = std::fread(pcm, sizeof(int16_t),
                          static_cast<size_t>(frames) * channels, f);
  std::fclose(f);
  if (got != static_cast<size_t>(frames) * channels) {
    std::fprintf(stderr, "WAV 数据不完整: %s\n", path);
    std::free(pcm);
    std::free(out);
    return nullptr;
  }
  for (int32_t i = 0; i < frames; ++i) {
    int32_t acc = 0;
    for (int c = 0; c < channels; ++c) acc += pcm[i * channels + c];
    out[i] = static_cast<float>(acc) / channels / 32768.0f;
  }
  std::free(pcm);
  *n_samples = frames;
  return out;
}

}  // namespace

int main(int argc, char **argv) {
  std::string model_dir = "models/onnx";
  const char *wav = nullptr;
  bool use_stdin = false;
  bool realtime = false;
  bool debug = false;
  bool require_detect = false;
  bm_kws::DetectorConfig config;

  for (int i = 1; i < argc; ++i) {
    const char *a = argv[i];
    if (!std::strcmp(a, "--model-dir") && i + 1 < argc) {
      model_dir = argv[++i];
    } else if (!std::strcmp(a, "--wav") && i + 1 < argc) {
      wav = argv[++i];
    } else if (!std::strcmp(a, "--stdin")) {
      use_stdin = true;
    } else if (!std::strcmp(a, "--threads") && i + 1 < argc) {
      config.num_threads = std::atoi(argv[++i]);
    } else if (!std::strcmp(a, "--chunk-ms") && i + 1 < argc) {
      config.chunk_ms = std::atoi(argv[++i]);
    } else if (!std::strcmp(a, "--score") && i + 1 < argc) {
      config.score = static_cast<float>(std::atof(argv[++i]));
    } else if (!std::strcmp(a, "--threshold") && i + 1 < argc) {
      config.threshold = static_cast<float>(std::atof(argv[++i]));
    } else if (!std::strcmp(a, "--gain-db") && i + 1 < argc) {
      config.gain_db = static_cast<float>(std::atof(argv[++i]));
    } else if (!std::strcmp(a, "--trailing-blanks") && i + 1 < argc) {
      config.trailing_blanks = std::atoi(argv[++i]);
    } else if (!std::strcmp(a, "--max-active-paths") && i + 1 < argc) {
      config.max_active_paths = std::atoi(argv[++i]);
    } else if (!std::strcmp(a, "--realtime")) {
      realtime = true;
    } else if (!std::strcmp(a, "--require-detect")) {
      require_detect = true;
    } else if (!std::strcmp(a, "--debug")) {
      debug = true;
    } else if (!std::strcmp(a, "-h") || !std::strcmp(a, "--help")) {
      Usage(argv[0]);
      return 0;
    } else {
      std::fprintf(stderr, "未知参数: %s\n", a);
      Usage(argv[0]);
      return 2;
    }
  }
  if (!use_stdin && !wav) {
    std::fprintf(stderr, "需要 --wav 或 --stdin\n");
    Usage(argv[0]);
    return 2;
  }
  config.model_dir = model_dir;
  config.debug = debug;

  float *samples = nullptr;
  int32_t n_samples = 0;
  if (!use_stdin) {
    samples = ReadWav(wav, &n_samples);
    if (!samples) return 1;
  }

  DemoState state;
  std::unique_ptr<bm_kws::KeywordDetector> detector;
  try {
    detector = std::make_unique<bm_kws::KeywordDetector>(config);

    // 接入方只需要在这里注册关键词（tokens @显示名）和对应的业务回调。
    // token 必须来自 models/onnx/tokens.txt。
    detector->RegisterKeyword(
        "wake_xiaohui", "x iǎo h uì x iǎo h uì @小慧小慧",
        [&state](const bm_kws::KeywordEvent &event) {
          state.Handle(event, "模拟业务：唤醒助手，亮屏并开始收音");
        });
    detector->RegisterKeyword(
        "light_on", "d ǎ k āi d ēng g uāng @打开灯光",
        [&state](const bm_kws::KeywordEvent &event) {
          state.Handle(event, "模拟业务：打开灯光");
        });
    detector->RegisterKeyword(
        "light_off", "g uān b ì d ēng g uāng @关闭灯光",
        [&state](const bm_kws::KeywordEvent &event) {
          state.Handle(event, "模拟业务：关闭灯光");
        });
    detector->RegisterKeyword(
        "alarm", "k āi sh ǐ b ào j ǐng @开始报警",
        [&state](const bm_kws::KeywordEvent &event) {
          state.Handle(event, "模拟业务：触发报警");
        });

    double t_init = NowMs();
    detector->Start();
    double init_ms = NowMs() - t_init;

    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::printf(
        "READY provider=cpu model_dir=%s keywords=%zu threads=%d gain_db=%.1f "
        "chunk_ms=%d mode=%s init_ms=%.1f\n",
        model_dir.c_str(), kKeywordCount, config.num_threads, config.gain_db,
        config.chunk_ms, use_stdin ? "stdin" : "wav", init_ms);

    const int32_t chunk_samples = 16000 * config.chunk_ms / 1000;
    const int32_t chunk_bytes = chunk_samples * 2;
    double t0 = NowMs();
    double audio_sec = 0.0;

    if (use_stdin) {
      std::vector<unsigned char> raw(static_cast<size_t>(chunk_bytes));
      bool done = false;
      while (!done) {
        size_t got = 0;
        while (got < raw.size()) {
          ssize_t r = read(STDIN_FILENO, raw.data() + got, raw.size() - got);
          if (r < 0) {
            if (errno == EINTR) continue;
            std::fprintf(stderr, "读标准输入失败: %s\n", std::strerror(errno));
            done = true;
            break;
          }
          if (r == 0) {
            done = true;
            break;
          }
          got += static_cast<size_t>(r);
        }
        if (got < 2) break;
        int32_t n = static_cast<int32_t>(got / 2);
        detector->FeedPcm16(reinterpret_cast<const int16_t *>(raw.data()), n);
        audio_sec += static_cast<double>(n) / 16000.0;
      }
    } else {
      audio_sec = static_cast<double>(n_samples) / 16000.0;
      for (int32_t off = 0; off < n_samples; off += chunk_samples) {
        int32_t n = n_samples - off < chunk_samples ? n_samples - off
                                                    : chunk_samples;
        detector->FeedAudio(samples + off, n);
        if (realtime) usleep(static_cast<useconds_t>(config.chunk_ms) * 1000);
      }
    }
    detector->Flush();

    double elapsed = NowMs() - t0;
    std::printf(
        "SUMMARY provider=cpu mode=%s wav=%s gain_db=%.1f dur_s=%.2f "
        "detections=%d hits=%s elapsed_ms=%.1f rtf=%.4f\n",
        use_stdin ? "stdin" : "wav", wav ? wav : "-", config.gain_db, audio_sec,
        state.detections, state.hits.empty() ? "-" : state.hits.c_str(), elapsed,
        audio_sec > 0 ? elapsed / (audio_sec * 1000.0) : 0.0);
    std::free(samples);
    if (require_detect && state.detections == 0) return 3;
    return 0;
  } catch (const std::exception &e) {
    std::fflush(stdout);
    std::fprintf(stderr, "ERROR: %s\n", e.what());
    std::free(samples);
    return 1;
  }
}
