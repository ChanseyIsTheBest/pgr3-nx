// pgr3-nx (2026-12-03, the user: "can we give an option to change motion blur quality and turn it on and off in in game
// settings menu"): PGR3's own row on the game menu's Settings tab (game_menu.h's SetGameMenuRows hook, set by
// renut_app.h before the menu is made): Motion blur, High / Low / Off (pgr3_motion_blur, render/draw.cpp; live: the
// motion blur's pipeline of the new value is made at its next draw). Under the anti-aliasing rows.
#pragma once

#include <string>
#include <vector>

#include "game_menu.h"
#include "game_menu_text.h"

namespace pgr3::menu {

struct MotionBlurText {
  const char *label, *high, *low, *help;  // help: %s is the menu's word for Off
};

// In the menu's languages' order (game_menu_text.h kMenuLanguageKeys).
inline const MotionBlurText kMotionBlurText[blur::kMenuLanguages] = {
    {"Motion blur", "High", "Low",
     "High: the game's own (10 samples). Low: 5 samples, about 0.8 ms less GPU time a frame. %s: no motion blur."},
    {"Flou de mouvement", "Élevé", "Faible",
     "Élevé : celui du jeu (10 échantillons). Faible : 5 échantillons, environ 0,8 ms de GPU en moins par image. "
     "%s : pas de flou de mouvement."},
    {"Bewegungsunschärfe", "Hoch", "Niedrig",
     "Hoch: wie im Spiel (10 Abtastungen). Niedrig: 5 Abtastungen, etwa 0,8 ms weniger GPU-Zeit pro Bild. "
     "%s: keine Bewegungsunschärfe."},
    {"Sfocatura di movimento", "Alta", "Bassa",
     "Alta: quella del gioco (10 campioni). Bassa: 5 campioni, circa 0,8 ms di GPU in meno per fotogramma. "
     "%s: nessuna sfocatura di movimento."},
    {"Desenfoque de movimiento", "Alto", "Bajo",
     "Alto: el del juego (10 muestras). Bajo: 5 muestras, unos 0,8 ms menos de GPU por fotograma. "
     "%s: sin desenfoque de movimiento."},
    {"Rozmycie ruchu", "Wysokie", "Niskie",
     "Wysokie: jak w grze (10 próbek). Niskie: 5 próbek, ok. 0,8 ms mniej czasu GPU na klatkę. %s: bez rozmycia ruchu."},
    {"Размытие в движении", "Высокое", "Низкое",
     "Высокое: как в игре (10 выборок). Низкое: 5 выборок, примерно на 0,8 мс меньше работы GPU за кадр. "
     "%s: без размытия в движении."},
    {"Desfoque de movimento", "Alto", "Baixo",
     "Alto: o do jogo (10 amostras). Baixo: 5 amostras, cerca de 0,8 ms a menos de GPU por quadro. "
     "%s: sem desfoque de movimento."},
    {"モーションブラー", "高", "低",
     "高：ゲーム本来（10サンプル）。低：5サンプル、1フレームあたりのGPU時間が約0.8ms短縮。%s：モーションブラーなし。"},
    {"모션 블러", "높음", "낮음",
     "높음: 게임 기본(10샘플). 낮음: 5샘플, 프레임당 GPU 시간 약 0.8ms 감소. %s: 모션 블러 없음."},
    {"动态模糊", "高", "低", "高：游戏原有效果（10 个采样）。低：5 个采样，每帧约减少 0.8 毫秒 GPU 时间。%s：无动态模糊。"},
    {"動態模糊", "高", "低", "高：遊戲原有效果（10 個取樣）。低：5 個取樣，每幀約減少 0.8 毫秒 GPU 時間。%s：無動態模糊。"},
};

// pgr3-nx (2026-12-03, the user: "an option in the settings off by default to map the right stick to RT"): the right
// stick as the accelerator (input_right_stick_throttle, sdk/src/input/switch/switch_input_driver.cpp; live).
struct ThrottleText {
  const char *label, *help;
};
inline const ThrottleText kThrottleText[blur::kMenuLanguages] = {
    {"Right stick throttle",
     "Push the right stick right to accelerate: all the way is full throttle, halfway is half. The right stick no "
     "longer moves the camera; ZR still accelerates fully."},
    {"Accélérateur au stick droit",
     "Poussez le stick droit vers la droite pour accélérer : à fond, plein gaz ; à mi-course, la moitié. Le stick droit "
     "ne déplace plus la caméra ; ZR accélère toujours à fond."},
    {"Gas mit dem rechten Stick",
     "Rechten Stick nach rechts drücken, um Gas zu geben: ganz ausgelenkt ist Vollgas, halb ist halbes Gas. Der rechte "
     "Stick bewegt die Kamera nicht mehr; ZR gibt weiterhin Vollgas."},
    {"Acceleratore sulla levetta destra",
     "Spingi la levetta destra verso destra per accelerare: fino in fondo è il massimo, a metà è metà. La levetta destra "
     "non muove più la telecamera; ZR accelera ancora al massimo."},
    {"Acelerador en el stick derecho",
     "Empuja el stick derecho hacia la derecha para acelerar: a fondo es aceleración máxima; a medias, la mitad. El "
     "stick derecho ya no mueve la cámara; ZR sigue acelerando al máximo."},
    {"Gaz na prawej gałce",
     "Przechyl prawą gałkę w prawo, aby przyspieszać: do końca to pełny gaz, do połowy – połowa. Prawa gałka nie porusza "
     "już kamerą; ZR nadal daje pełny gaz."},
    {"Газ правым стиком",
     "Отклоните правый стик вправо для газа: до упора — полный газ, наполовину — половина. Правый стик больше не "
     "управляет камерой; ZR по-прежнему даёт полный газ."},
    {"Acelerador no analógico direito",
     "Empurre o analógico direito para a direita para acelerar: até ao fim é aceleração máxima, a meio é metade. O "
     "analógico direito deixa de mover a câmara; ZR continua a acelerar ao máximo."},
    {"右スティックでアクセル",
     "右スティックを右に倒すとアクセル：最後まで倒すと全開、半分で半分。右スティックでカメラは動かなくなります。ZRは引き続き全開です。"},
    {"오른쪽 스틱 가속",
     "오른쪽 스틱을 오른쪽으로 밀면 가속: 끝까지 밀면 최대, 절반이면 절반. 오른쪽 스틱으로 카메라를 움직일 수 없게 됩니다. ZR은 계속 "
     "최대 가속입니다."},
    {"右摇杆油门", "向右推右摇杆加速：推到底为全油门，推一半为一半油门。右摇杆不再控制镜头；ZR 仍为全油门。"},
    {"右搖桿油門", "向右推右搖桿加速：推到底為全油門，推一半為一半油門。右搖桿不再控制鏡頭；ZR 仍為全油門。"},
};

// pgr3-nx (2026-12-03, the user: "split MSAA and SMAA settings for docked and handheld"): the mode in each row's label.
struct ModeText {
  const char *handheld, *docked;
};
inline const ModeText kModeText[blur::kMenuLanguages] = {
    {"handheld", "TV"},          {"portable", "TV"},        {"Handheld", "TV"},        {"portatile", "TV"},
    {"portátil", "TV"},          {"przenośny", "TV"},       {"портативный", "ТВ"},     {"portátil", "TV"},
    {"携帯モード", "TVモード"}, {"휴대 모드", "TV 모드"}, {"掌机模式", "电视模式"}, {"掌機模式", "TV模式"},
};

// The base's one row for both modes as two: its key's per-mode keys (banjo_renut_tuning.cpp), each with its default.
inline void SplitRow(std::vector<blur::GameMenuDialog::Setting> &settings, const std::string &key,
                     const ModeText &mode, const char *handheld_raw, const char *docked_raw) {
  for (size_t i = 0; i < settings.size(); ++i) {
    if (settings[i].key != key)
      continue;
    blur::GameMenuDialog::Setting h = settings[i], d = settings[i];
    h.key = key + "_handheld";
    d.key = key + "_docked";
    h.label = settings[i].label + " (" + mode.handheld + ")";
    d.label = settings[i].label + " (" + mode.docked + ")";
    for (int c = 0; c < int(h.choices.size()); ++c) {
      if (h.choices[c].raw == handheld_raw)
        h.default_choice = c;
      if (d.choices[c].raw == docked_raw)
        d.default_choice = c;
    }
    settings[i] = std::move(h);
    settings.insert(settings.begin() + long(i) + 1, std::move(d));
    return;
  }
}

inline void Rows(std::vector<blur::GameMenuDialog::Setting> &settings, int language_row, const std::string &) {
  const int lang = language_row >= 0 && language_row < blur::kMenuLanguages ? language_row : 0;
  // The release's defaults (app/pgr3_switch_defaults.toml): SMAA in both modes, MSAA off handheld and 4x docked.
  SplitRow(settings, "banjo_renut_smaa", kModeText[lang], "true", "true");
  SplitRow(settings, "msaa_level", kModeText[lang], "1", "4");
  // Docked's fixed resolution: 720 lines is PGR3's default (the menu's reset goes there).
  for (auto &s : settings)
    if (s.key == "banjo_renut_render_height_docked")
      for (int c = 0; c < int(s.choices.size()); ++c)
        if (s.choices[c].raw == "720")
          s.default_choice = c;
  const MotionBlurText &t =
      kMotionBlurText[language_row >= 0 && language_row < blur::kMenuLanguages ? language_row : 0];
  const std::string off = blur::GameMenuText(blur::C_OFF);
  std::string help = t.help;
  if (const size_t at = help.find("%s"); at != std::string::npos)
    help.replace(at, 2, off);
  blur::GameMenuDialog::Setting x;
  x.label = t.label;
  x.key = "pgr3_motion_blur";
  x.help = std::move(help);
  x.choices = {{t.high, "0", "0"}, {t.low, "1", "1"}, {off, "2", "2"}};
  x.default_choice = 0;  // High: the game's own
  // Under the anti-aliasing rows (SMAA, then MSAA, each per mode); at the end when none is there.
  size_t at = settings.size();
  for (size_t i = 0; i < settings.size(); ++i)
    if (settings[i].key.rfind("msaa_level", 0) == 0 || settings[i].key.rfind("banjo_renut_smaa", 0) == 0)
      at = i + 1;
  settings.insert(settings.begin() + long(at), std::move(x));
  // The right stick as the accelerator, under Motion blur (off by default: it takes the camera off the right stick).
  const ThrottleText &tt =
      kThrottleText[language_row >= 0 && language_row < blur::kMenuLanguages ? language_row : 0];
  blur::GameMenuDialog::Setting y;
  y.label = tt.label;
  y.key = "input_right_stick_throttle";
  y.help = tt.help;
  y.choices = {{off, "false", "false"}, {blur::GameMenuText(blur::C_ON), "true", "true"}};
  y.default_choice = 0;  // Off
  settings.insert(settings.begin() + long(at) + 1, std::move(y));
}

}  // namespace pgr3::menu
