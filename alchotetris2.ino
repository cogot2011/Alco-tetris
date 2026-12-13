#include <LedControl.h>

// Матрицы: DIN=11, CLK=13, CS=10, количество = 2
LedControl lc = LedControl(11, 13, 10, 2);

const int PIN_ALCO = A0;
const int PIN_JOY_X = A1;
const int PIN_JOY_Y = A2;
const int PIN_JOY_SW = 2;

int alcoBase = 300;
byte grid[16][8];
int score = 0;
float promille = 0.0;

const uint16_t shapes[7][4] = {
  {0x0F00, 0x2222, 0x00F0, 0x4444}, // I
  {0x8E00, 0x6440, 0x0E20, 0x44C0}, // J
  {0x2E00, 0x4460, 0x0E80, 0xC440}, // L
  {0x6600, 0x6600, 0x6600, 0x6600}, // O
  {0x6C00, 0x4620, 0x06C0, 0x8C40}, // S
  {0x4E00, 0x4640, 0x0E40, 0x4C40}, // T
  {0xC600, 0x2640, 0x0C60, 0x4C80}  // Z
};

int curType, curRot, curX, curY;
unsigned long lastFall = 0;
unsigned long lastMove = 0;
unsigned long lastDrunkSpin = 0;
unsigned long lastPrint = 0;
bool lastBtn = HIGH;

void setup() {
  Serial.begin(9600);
  pinMode(PIN_JOY_SW, INPUT_PULLUP);

  for (int i = 0; i < 2; i++) {
    lc.shutdown(i, false);
    lc.setIntensity(i, 5);
    lc.clearDisplay(i);
  }

  // Прогрев и калибровка 4 секунды (пока мигает точка в углу, не дышать на датчик)
  int maxClean = 0;
  unsigned long t = millis();
  while (millis() - t < 4000) {
    int v = analogRead(PIN_ALCO);
    if (v > maxClean) maxClean = v;
    lc.setLed(0, 0, 0, (millis() / 200) % 2); // Мигаем одной точкой во время калибровки
    delay(20);
  }
  lc.clearDisplay(0);

  // Ставим высокий запас (+90 попугаев), чтобы от фонового прогрева НИКОГДА не крутилось само!
  alcoBase = maxClean + 90;

  randomSeed(analogRead(A3));
  resetGame();
}

void loop() {
  // 1. Читаем алкотестер
  int rawAlco = analogRead(PIN_ALCO);

  // Если фоновый уровень медленно ползет вверх при прогреве (без резкого выдоха), плавно подтягиваем базу
  if (rawAlco > alcoBase - 60 && rawAlco < alcoBase) {
    alcoBase = rawAlco + 80;
  }

  if (rawAlco <= alcoBase) {
    promille = 0.0;
  } else {
    promille = map(constrain(rawAlco, alcoBase, 950), alcoBase, 950, 15, 250) / 100.0;
  }

  if (millis() - lastPrint > 500) {
    lastPrint = millis();
    Serial.print("MQ3: "); Serial.print(rawAlco);
    Serial.print(" (Porog: "); Serial.print(alcoBase);
    Serial.print(") | ALCO: "); Serial.print(promille, 2);
    Serial.print(" | OCHKI: "); Serial.println(score);
  }

  // 2. Джойстик
  int joyX = analogRead(PIN_JOY_X);
  int joyY = analogRead(PIN_JOY_Y);

  // 3. Движение влево / вправо
  if (millis() - lastMove > 150) {
    if (joyX < 300) {
      if (isValid(curType, curRot, curX - 1, curY)) curX--;
      lastMove = millis();
    } else if (joyX > 700) {
      if (isValid(curType, curRot, curX + 1, curY)) curX++;
      lastMove = millis();
    }
  }

  // 4. Ручной поворот ТОЛЬКО по нажатию на кнопку джойстика
  bool btn = digitalRead(PIN_JOY_SW);
  if (btn == LOW && lastBtn == HIGH) {
    int nextRot = (curRot + 1) % 4;
    if (isValid(curType, nextRot, curX, curY)) curRot = nextRot;
    delay(40);
  }
  lastBtn = btn;

  // 5. Пьяное вращение срабатывает ТОЛЬКО при реальных промилле (> 0.10)
  if (promille > 0.10) {
    unsigned long spinDelay = constrain(2200 - (promille * 750), 220, 2200);
    if (millis() - lastDrunkSpin > spinDelay) {
      lastDrunkSpin = millis();
      int nextRot = (curRot + 1) % 4;
      if (isValid(curType, nextRot, curX, curY)) curRot = nextRot;
    }
  }

  // 6. Падение фигуры
  unsigned long fallDelay = (joyY > 700 || joyY < 300) ? 120 : 850;
  if (millis() - lastFall > fallDelay) {
    lastFall = millis();
    if (isValid(curType, curRot, curX, curY + 1)) {
      curY++;
    } else {
      lockShape();
      clearLines(); // Проверяем и удаляем собранные линии
      spawnShape();
    }
  }

  drawField();
}

void blinkGameOver() {
  for (int k = 0; k < 3; k++) {
    for (int addr = 0; addr < 2; addr++) {
      for (int row = 0; row < 8; row++) {
        lc.setRow(addr, row, 0xFF);
      }
    }
    delay(250);
    lc.clearDisplay(0);
    lc.clearDisplay(1);
    delay(250);
  }
}

void resetGame() {
  memset(grid, 0, sizeof(grid));
  score = 0;
  spawnShape();
}

void spawnShape() {
  curType = random(0, 7);
  curRot = 0;
  curX = 2;
  curY = 0;
  if (!isValid(curType, curRot, curX, curY)) {
    blinkGameOver();
    resetGame();
  }
}

bool isValid(int type, int rot, int nx, int ny) {
  uint16_t mask = shapes[type][rot];
  for (int py = 0; py < 4; py++) {
    for (int px = 0; px < 4; px++) {
      if (mask & (0x8000 >> (py * 4 + px))) {
        int gx = nx + px;
        int gy = ny + py;
        if (gx < 0 || gx >= 8 || gy >= 16) return false;
        if (gy >= 0 && grid[gy][gx]) return false;
      }
    }
  }
  return true;
}

void lockShape() {
  uint16_t mask = shapes[curType][curRot];
  for (int py = 0; py < 4; py++) {
    for (int px = 0; px < 4; px++) {
      if (mask & (0x8000 >> (py * 4 + px))) {
        int gx = curX + px;
        int gy = curY + py;
        if (gy >= 0 && gy < 16 && gx >= 0 && gx < 8) {
          grid[gy][gx] = 1;
        }
      }
    }
  }
}

// --- ПРОВЕРКА И СЖИГАНИЕ СОБРАННЫХ ЛИНИЙ ---
void clearLines() {
  int lines = 0;
  // Идем снизу вверх (от 15-й строки до 0-й)
  for (int y = 15; y >= 0; y--) {
    bool full = true;
    for (int x = 0; x < 8; x++) {
      if (grid[y][x] == 0) {
        full = false;
        break;
      }
    }

    // Если все 8 клеток в ряду заполнены:
    if (full) {
      lines++;
      // Мигаем собранной линией 1 раз перед исчезновением
      for (int x = 0; x < 8; x++) grid[y][x] = 0;
      drawField();
      delay(120);

      // Сдвигаем все верхние ряды на 1 клетку вниз
      for (int ty = y; ty > 0; ty--) {
        for (int x = 0; x < 8; x++) {
          grid[ty][x] = grid[ty - 1][x];
        }
      }
      // Самую верхнюю строку очищаем
      for (int x = 0; x < 8; x++) {
        grid[0][x] = 0;
      }
      y++; // Проверяем этот же уровень снова (если сгорело 2+ линии подряд)
    }
  }
  if (lines > 0) score += lines * 100;
}

void drawField() {
  byte temp[16][8];
  memcpy(temp, grid, sizeof(grid));

  uint16_t mask = shapes[curType][curRot];
  for (int py = 0; py < 4; py++) {
    for (int px = 0; px < 4; px++) {
      if (mask & (0x8000 >> (py * 4 + px))) {
        int gx = curX + px;
        int gy = curY + py;
        if (gy >= 0 && gy < 16 && gx >= 0 && gx < 8) temp[gy][gx] = 1;
      }
    }
  }

  for (int y = 0; y < 16; y++) {
    int addr = (y < 8) ? 0 : 1;
    int localY = y % 8;
    for (int x = 0; x < 8; x++) {
      lc.setLed(addr, x, 7 - localY, temp[y][x]);
    }
  }
}
