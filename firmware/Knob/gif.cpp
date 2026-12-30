#include "gif.h"
#include "photo.h"
#include "gif_decoder.h"
#include <string.h>
#include <vector>
#ifdef ARDUINO
#include <Arduino.h>
static uint32_t memoryLeft() { return ESP.getFreePsram(); }
#else
static uint32_t memoryLeft() { return 8 << 20; }
#endif

static const int SIZE = PHOTO_SIZE, MAX_SIDE = 640;

// ---------- Links ----------

static bool startsWith(const std::string &s, const char *with) { return !s.compare(0, strlen(with), with); }

// https://<Projekt>.supabase.co/storage/v1/object/public/... Ob es das eigene Projekt ist, prueft net.cpp
bool gifIsPhoto(const std::string &link) {
  size_t host = link.find('/', 8);
  static const std::string END = ".supabase.co", PATH = "/storage/v1/object/public/";
  return startsWith(link, "https://") && host != std::string::npos && host > 8 + END.size() &&
         !link.compare(host - END.size(), END.size(), END) && !link.compare(host, PATH.size(), PATH);
}

std::string gifTakeLink(std::string &text) {
  static const char *HOSTS[] = {"https://tenor.com/", "https://www.tenor.com/", "https://media.tenor.com/", "https://media1.tenor.com/", "https://c.tenor.com/"};
  for (size_t from = text.find("https://"); from != std::string::npos; from = text.find("https://", from + 1)) {
    size_t end = text.find_first_of(" \t\r\n\"<>\\", from);
    if (end == std::string::npos) end = text.size();
    std::string link = text.substr(from, end - from);
    bool known = gifIsPhoto(link);
    for (const char *host : HOSTS) known |= startsWith(link, host);
    if (!known) continue;
    text.erase(from, end - from);
    if (from && from < text.size() && text[from] == ' ' && text[from - 1] == ' ') text.erase(from, 1);
    size_t a = text.find_first_not_of(" \r\n\t"), b = text.find_last_not_of(" \r\n\t");
    text = a == std::string::npos ? "" : text.substr(a, b - a + 1);
    return link;
  }
  return "";
}

// Aufbau: https://media1.tenor.com/m/<11 Zeichen>AAAA<Fassung>/name.gif
std::string gifMedia(const std::string &text, char version) {
  for (size_t at = text.find("https://"); at != std::string::npos; at = text.find("https://", at + 1)) {
    std::string url = text.substr(at, text.find_first_of(" \t\r\n\"'<>\\", at) - at);
    size_t id;
    if (startsWith(url, "https://media1.tenor.com/m/")) id = 27;
    else if (startsWith(url, "https://media.tenor.com/")) id = 24;
    else if (startsWith(url, "https://c.tenor.com/")) id = 20;
    else continue;
    size_t slash = url.find('/', id);
    if (slash != id + 16 || url.size() < slash + 5 || url.compare(url.size() - 4, 4, ".gif")) continue;
    if (version) url.replace(slash - 5, 5, std::string("AAAA") + version);
    return url;
  }
  return "";
}

// ---------- Abspielen ----------

// Laenge bis zum Schlusszeichen, 0 wenn der Aufbau nicht stimmt. Der Decoder prueft das nicht und
// liest bei einer beschaedigten Datei ueber seine Puffer hinaus.
static int checked(const uint8_t *d, int size, int &frames) {
  frames = 0;
  if (size < 14 || (memcmp(d, "GIF89a", 6) && memcmp(d, "GIF87a", 6))) return 0;
  int w = d[6] | d[7] << 8, h = d[8] | d[9] << 8, at = 13;
  if (w < 1 || h < 1 || w > MAX_SIDE || h > MAX_SIDE) return 0;
  if (d[10] & 0x80) at += 3 << ((d[10] & 7) + 1);
  while (at < size) {
    uint8_t type = d[at++];
    if (type == ';') return frames ? at : 0;
    if (type == '!') {
      if (at + 1 >= size) return 0;
      uint8_t label = d[at++];
      if (label != 0xf9 && label != 0xff && label != 0xfe) return 0;
      if (label == 0xf9 && (at + 6 > size || d[at] != 4 || d[at + 5])) return 0;
    } else if (type == ',') {
      if (at + 10 > size) return 0;
      int x = d[at] | d[at + 1] << 8, y = d[at + 2] | d[at + 3] << 8, fw = d[at + 4] | d[at + 5] << 8, fh = d[at + 6] | d[at + 7] << 8;
      if (fw < 1 || fh < 1 || x + fw > w || y + fh > h) return 0;
      uint8_t flags = d[at + 8];
      at += 9;
      if (flags & 0x80) at += 3 << ((flags & 7) + 1);
      if (at + 1 >= size || d[at] < 2 || d[at] > 8 || !d[at + 1]) return 0;   // Codebreite, mindestens ein Datenblock
      at++;
      frames++;
    } else return 0;
    while (at < size && d[at]) at += d[at] + 1;   // Datenbloecke
    if (at >= size) return 0;
    at++;
  }
  return 0;
}

bool gifValid(const uint8_t *data, int size) { int frames; return checked(data, size, frames) > 0; }

static std::shared_ptr<Gif> playing;
static void *decoder;
static uint16_t *canvas, back;             // Bild in Originalgroesse
static int width, height, total, shownW, shownH, left, top;   // Groesse im GIF, Anzahl Bilder, Lage auf dem Display
static struct { bool on; int x, y, w, h; } wipe;               // vor dem naechsten Bild zu leeren
// Fertige Bilder. Passen alle in den Speicher, laeuft das GIF ab der zweiten Runde ohne Rechnen
struct Frame { uint16_t *px; int ms; };
static std::vector<Frame> frames;
static bool keep, complete;
static size_t current;

static void drawLine(int x, int y, int w, int h, int line, int disposal, int transparent, const uint8_t *px, const uint16_t *palette) {
  if (line == 0) wipe = {disposal == 2, x, y, w, h};
  if (line < 0 || line >= h || y + line >= height || x + w > width) return;
  uint16_t *row = canvas + (y + line) * width + x;
  for (int i = 0; i < w; i++) if (px[i] != transparent) row[i] = palette[px[i]];
}

// Mischt zwei RGB565-Farben, t von 0 bis 32
static inline uint32_t spread(uint16_t c) { return (c | (uint32_t)c << 16) & 0x07e0f81f; }
static inline uint32_t mix(uint32_t a, uint32_t b, uint32_t t) { return (a * (32 - t) + b * t) >> 5 & 0x07e0f81f; }

// Weich skaliert, Stellen in 1/65536 Pixel
static void scaleTo(uint16_t *out) {
  int stepX = (width << 16) / shownW, stepY = (height << 16) / shownH;
  for (int y = 0; y < SIZE; y++) {
    uint16_t *row = out + y * SIZE;
    if (y < top || y >= top + shownH) { for (int x = 0; x < SIZE; x++) row[x] = back; continue; }
    int sy = (y - top) * stepY + stepY / 2 - 32768;
    if (sy < 0) sy = 0;
    int y0 = sy >> 16, ty = sy >> 11 & 31;
    if (y0 > height - 1) y0 = height - 1;
    const uint16_t *a = canvas + y0 * width, *b = y0 + 1 < height ? a + width : a;
    for (int x = 0; x < SIZE; x++) {
      if (x < left || x >= left + shownW) { row[x] = back; continue; }
      int sx = (x - left) * stepX + stepX / 2 - 32768;
      if (sx < 0) sx = 0;
      int x0 = sx >> 16, tx = sx >> 11 & 31;
      if (x0 > width - 1) x0 = width - 1;
      int x1 = x0 + 1 < width ? x0 + 1 : x0;
      uint32_t c = mix(mix(spread(a[x0]), spread(a[x1]), tx), mix(spread(b[x0]), spread(b[x1]), tx), ty);
      row[x] = c | c >> 16;
    }
  }
}

static void stopDecoder() {
  free(decoder);
  free(canvas);
  decoder = nullptr;
  canvas = nullptr;
}

bool gifOpen(std::shared_ptr<Gif> gif, uint16_t background) {
  gifClose();
  if (gif && gif->still) { playing = gif; return gif->data; }
  int size = gif && gif->data ? checked(gif->data, gif->size, total) : 0;
  if (!size) return false;
  playing = gif;
  back = background;
  wipe = {};
  width = gif->data[6] | gif->data[7] << 8;
  height = gif->data[8] | gif->data[9] << 8;
  // Kurze Seite fuellt den Kreis. Bei sehr breiten oder hohen Bildern Rand lassen, sonst fehlt zu viel
  float scale = (float)SIZE / (width < height ? width : height), most = 1.4f * SIZE / (width > height ? width : height);
  if (scale > most) scale = most;
  shownW = (int)(width * scale + .5f);
  shownH = (int)(height * scale + .5f);
  if (shownW < 1 || shownH < 1) { gifClose(); return false; }
  left = (SIZE - shownW) / 2;
  top = (SIZE - shownH) / 2;
  decoder = photoAlloc(gifDecoderSize());   // rund 25 KB
  canvas = (uint16_t *)photoAlloc(width * height * 2);
  if (!decoder || !canvas || !gifDecoderOpen(decoder, gif->data, size, drawLine)) { gifClose(); return false; }
  for (int i = 0; i < width * height; i++) canvas[i] = back;
  keep = memoryLeft() > (uint32_t)total * SIZE * SIZE * 2 + (3 << 19);   // 1,5 MB fuer Fotos und Netz frei lassen
  return true;
}

int gifFrame() {
  if (playing && playing->still) return 60000;
  if (complete) {
    current = (current + 1) % frames.size();
    return frames[current].ms;
  }
  if (!decoder) return -1;
  if (wipe.on)
    for (int y = wipe.y; y < wipe.y + wipe.h && y < height; y++)
      for (int x = wipe.x; x < wipe.x + wipe.w && x < width; x++) canvas[y * width + x] = back;
  wipe.on = false;
  int ms = 0, more = gifDecoderFrame(decoder, &ms);
  if (more < 0) return -1;
  if (ms < 20) ms = 100;                    // wie im Browser: 0 und 10 ms bedeuten "normal"
  if (total == 1) ms = 60000;               // Standbild
  if (keep || frames.empty()) {
    uint16_t *px = (uint16_t *)photoAlloc(SIZE * SIZE * 2);
    if (px) frames.push_back({px, ms});
    else if (frames.empty()) return -1;
    else keep = false;                      // Speicher doch zu knapp: ab hier ein Bild wiederverwenden
  }
  current = frames.size() - 1;
  scaleTo(frames[current].px);
  if (!more) {
    if (keep) { complete = true; stopDecoder(); }
    else gifDecoderRewind(decoder);
  }
  return ms;
}

const uint16_t *gifPixels() { return playing && playing->still ? (const uint16_t *)playing->data : frames.empty() ? nullptr : frames[current].px; }

void gifClose() {
  stopDecoder();
  for (Frame &f : frames) free(f.px);
  frames.clear();
  keep = complete = false;
  current = 0;
  playing.reset();
}
