/*  Level-Based Memory Game with Dynamic Timing
 *  3 LEDs  : pins 8, 9, 10
 *  3 BTN   : pins 2, 3, 4 (INPUT_PULLUP)
 *  Buzzer  : pin 13
 *  EEPROM  : stores highest level reached
 *
 *  Non-blocking: uses millis(), no delay()
 */

#include <EEPROM.h>

// ====== CONFIG: LED POLARITY ===================================
// 1  -> LEDs wired ACTIVE-LOW  (anode to +5V, cathode to pin+resistor)
// 0  -> LEDs wired ACTIVE-HIGH (anode to pin+resistor, cathode to GND)
#define LED_ACTIVE_LOW 1

// ====== PIN DEFINITIONS ========================================
const int NUM_BUTTONS = 3;

const int buttonPins[NUM_BUTTONS] = {2, 3, 4};   // buttons (INPUT_PULLUP)
const int ledPins[NUM_BUTTONS]    = {8, 9, 10};  // LEDs
const int buzzerPin               = 13;

#if LED_ACTIVE_LOW
const int LED_ON  = LOW;
const int LED_OFF = HIGH;
#else
const int LED_ON  = HIGH;
const int LED_OFF = LOW;
#endif

// ====== GAME CONSTANTS =========================================
const int BASE_PATTERN_LEN   = 3;    // first level length
const int MAX_LEVEL          = 10;   // max level
const int MAX_SEQUENCE_LEN   = BASE_PATTERN_LEN + MAX_LEVEL - 1;

const unsigned long DEBOUNCE_DELAY = 40;  // ms
const int EEPROM_ADDR_HIGHSCORE    = 0;

// whole sequence (indexes 0..2 for 3 LEDs)
int sequenceArr[MAX_SEQUENCE_LEN];

// ====== GAME STATE =============================================
enum GameState {
  STATE_PLAY_SEQUENCE,
  STATE_WAIT_INPUT,
  STATE_FEEDBACK_SUCCESS,
  STATE_FEEDBACK_ERROR
};

GameState gameState;

int level         = 1;
int currentLength = BASE_PATTERN_LEN;
int highScore     = 0;

// play-sequence state
int playIndex           = 0;
bool stepLedOn          = false;
int currentLedPin       = -1;
unsigned long lastStepMs = 0;

// input state
int userIndex           = 0;

// feedback state
bool feedbackLedOn        = false;
int  feedbackFlashCount   = 0;
unsigned long lastFeedbackMs = 0;

// button debounce
int lastButtonReading[NUM_BUTTONS];
int buttonState[NUM_BUTTONS];
unsigned long lastDebounceTime[NUM_BUTTONS];

// ====== HELPERS ================================================

unsigned long getStepDurationMs() {
  // duration decreases as level increases (but not below 200 ms)
  int base = 400;
  int dec  = 25;
  int d = base - (level - 1) * dec;
  if (d < 200) d = 200;
  return (unsigned long)d;
}

void generateSequence() {
  for (int i = 0; i < MAX_SEQUENCE_LEN; i++) {
    sequenceArr[i] = random(0, NUM_BUTTONS);  // 0..2
  }
}

void loadHighScore() {
  highScore = EEPROM.read(EEPROM_ADDR_HIGHSCORE);
  if (highScore == 0xFF || highScore < 0 || highScore > 100) {
    highScore = 0;
  }
}

void updateHighScore(int score) {
  if (score > highScore) {
    highScore = score;
    EEPROM.update(EEPROM_ADDR_HIGHSCORE, (byte)highScore);
    Serial.print("New high score: ");
    Serial.println(highScore);
  }
}

void setAllLeds(int state) {
  for (int i = 0; i < NUM_BUTTONS; i++) {
    digitalWrite(ledPins[i], state);
  }
}

// ====== PLAY SEQUENCE (NON-BLOCKING) ===========================
void playSequence() {
  unsigned long now = millis();
  unsigned long stepDuration = getStepDurationMs();
  unsigned long gapDuration  = stepDuration / 2;

  if (playIndex >= currentLength) {
    // done showing, go to input phase
    stepLedOn = false;
    currentLedPin = -1;
    userIndex = 0;
    gameState = STATE_WAIT_INPUT;
    return;
  }

  if (!stepLedOn) {
    // waiting gap before next LED
    if (now - lastStepMs >= gapDuration) {
      int idx = sequenceArr[playIndex];
      currentLedPin = ledPins[idx];

      digitalWrite(currentLedPin, LED_ON);

      int baseFreq = 400;
      int freq = baseFreq + idx * 150;
      tone(buzzerPin, freq, (unsigned int)stepDuration); // non-blocking tone

      stepLedOn = true;
      lastStepMs = now;
    }
  } else {
    // LED currently on, turn it off after duration
    if (now - lastStepMs >= stepDuration) {
      digitalWrite(currentLedPin, LED_OFF);
      stepLedOn = false;
      lastStepMs = now;
      playIndex++;
    }
  }
}

// ====== INPUT + DEBOUNCE =======================================
// return: 0 none / 1 correct, continue / 2 correct, finished / -1 wrong
int readUserInput() {
  unsigned long now = millis();
  int result = 0;

  for (int i = 0; i < NUM_BUTTONS; i++) {
    int reading = digitalRead(buttonPins[i]);

    if (reading != lastButtonReading[i]) {
      lastDebounceTime[i] = now;
      lastButtonReading[i] = reading;
    }

    if ((now - lastDebounceTime[i]) >= DEBOUNCE_DELAY) {
      if (reading != buttonState[i]) {
        buttonState[i] = reading;

        // button press (active low)
        if (buttonState[i] == LOW) {
          int expected = sequenceArr[userIndex];

          if (i == expected) {
            // correct
            tone(buzzerPin, 700 + i * 100, 120);
            userIndex++;

            if (userIndex >= currentLength) {
              result = 2;   // sequence done
            } else {
              result = 1;   // correct so far
            }
          } else {
            // wrong
            result = -1;
          }
        }
      }
    }
  }

  return result;
}

// ====== EVALUATE ===============================================
void evaluate(int inputResult) {
  if (inputResult == -1) {
    Serial.println("Wrong input");
    updateHighScore(level - 1);
    gameState = STATE_FEEDBACK_ERROR;
    feedbackLedOn = false;
    feedbackFlashCount = 0;
    lastFeedbackMs = millis();
    tone(buzzerPin, 200, 300);
  } else if (inputResult == 2) {
    Serial.println("Level cleared!");
    updateHighScore(level);
    gameState = STATE_FEEDBACK_SUCCESS;
    feedbackLedOn = false;
    feedbackFlashCount = 0;
    lastFeedbackMs = millis();
    tone(buzzerPin, 800, 250);
  }
}

// ====== FEEDBACK HANDLERS ======================================
void handleSuccessFeedback() {
  unsigned long now = millis();
  unsigned long interval = 150;

  if (now - lastFeedbackMs >= interval) {
    lastFeedbackMs = now;
    feedbackLedOn = !feedbackLedOn;
    setAllLeds(feedbackLedOn ? LED_ON : LED_OFF);

    if (!feedbackLedOn) {
      feedbackFlashCount++;
    }

    if (feedbackFlashCount >= 3) {
      // next level
      setAllLeds(LED_OFF);
      level++;
      if (level > MAX_LEVEL) {
        level = 1;
        generateSequence(); // new run after max level
      }

      currentLength = BASE_PATTERN_LEN + (level - 1);
      if (currentLength > MAX_SEQUENCE_LEN) {
        currentLength = MAX_SEQUENCE_LEN;
      }

      playIndex = 0;
      stepLedOn = false;
      currentLedPin = -1;
      lastStepMs = millis();
      gameState = STATE_PLAY_SEQUENCE;
    }
  }
}

void handleErrorFeedback() {
  unsigned long now = millis();
  unsigned long interval = 200;

  if (now - lastFeedbackMs >= interval) {
    lastFeedbackMs = now;
    feedbackLedOn = !feedbackLedOn;
    setAllLeds(feedbackLedOn ? LED_ON : LED_OFF);

    if (!feedbackLedOn) {
      feedbackFlashCount++;
    }

    if (feedbackFlashCount >= 4) {
      // restart from level 1
      setAllLeds(LED_OFF);
      level = 1;
      currentLength = BASE_PATTERN_LEN;
      generateSequence();

      playIndex = 0;
      stepLedOn = false;
      currentLedPin = -1;
      lastStepMs = millis();
      gameState = STATE_PLAY_SEQUENCE;
    }
  }
}

// ====== SETUP & LOOP ===========================================
void setup() {
  Serial.begin(9600);

  // buttons
  for (int i = 0; i < NUM_BUTTONS; i++) {
    pinMode(buttonPins[i], INPUT_PULLUP);
    lastButtonReading[i] = HIGH;
    buttonState[i] = HIGH;
    lastDebounceTime[i] = 0;
  }

  // LEDs
  for (int i = 0; i < NUM_BUTTONS; i++) {
    pinMode(ledPins[i], OUTPUT);
    digitalWrite(ledPins[i], LED_OFF);
  }

  pinMode(buzzerPin, OUTPUT);

  randomSeed(analogRead(A0));
  loadHighScore();
  Serial.print("High score (EEPROM): ");
  Serial.println(highScore);

  generateSequence();

  level         = 1;
  currentLength = BASE_PATTERN_LEN;

  playIndex     = 0;
  stepLedOn     = false;
  currentLedPin = -1;
  lastStepMs    = millis();

  gameState = STATE_PLAY_SEQUENCE;
}

void loop() {
  switch (gameState) {
    case STATE_PLAY_SEQUENCE:
      playSequence();
      break;

    case STATE_WAIT_INPUT: {
      int r = readUserInput();
      if (r != 0) {
        evaluate(r);
      }
      break;
    }

    case STATE_FEEDBACK_SUCCESS:
      handleSuccessFeedback();
      break;

    case STATE_FEEDBACK_ERROR:
      handleErrorFeedback();
      break;
  }
}
