#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <Servo.h>

// LCD
LiquidCrystal_I2C lcd(0x27, 16, 2);

// Pin mapping
const byte COIN_PIN = 2;
const byte BUTTON_1_PIN = 4;
const byte BUTTON_2_PIN = 7;
const byte SERVO_1_PIN = 9;
const byte SERVO_2_PIN = 10;

// Vending settings
const byte ITEM_PRICE = 5;
const byte INITIAL_STOCK = 10;
const int SERVO_HOME_ANGLE = 170;
const int SERVO_SELL_ANGLE = 45;
const unsigned int SERVO_STEP_DELAY_MS = 15;
const unsigned int SERVO_HOLD_MS = 500;
const unsigned int SELECTED_SCREEN_MS = 350;
const unsigned long DISPLAY_PAGE_TIME_MS = 2000;

// Coin settings
const unsigned long COIN_FINISH_TIME_MS = 500;
const unsigned long COIN_EDGE_FILTER_US = 15000;

// Button settings
const unsigned long BUTTON_DEBOUNCE_MS = 40;
const unsigned long BUTTON_RELEASE_MS = 50;

// Servo objects
Servo servo1;
Servo servo2;

int servo1Position = SERVO_HOME_ANGLE;
int servo2Position = SERVO_HOME_ANGLE;

// Coin interrupt variables
volatile byte coinPulseCount = 0;
volatile unsigned long lastCoinEdgeMicros = 0;

// Money variables
unsigned long balance = 0;
unsigned long totalReceived = 0;

unsigned long coin1Count = 0;
unsigned long coin2Count = 0;
unsigned long coin5Count = 0;
unsigned long coin10Count = 0;

// Pen stock variables
byte item1Stock = INITIAL_STOCK;
byte item2Stock = INITIAL_STOCK;

// LCD variables
char previousLine1[17] = "";
char previousLine2[17] = "";

bool temporaryScreenActive = false;
unsigned long temporaryScreenUntil = 0;
byte displayPage = 0;
unsigned long lastDisplayPageChange = 0;

// System variables
bool systemBusy = false;
bool buttonsLocked = false;
unsigned long buttonReleaseStart = 0;

struct ButtonData {
  byte pin;
  byte number;
  bool lastReading;
  bool stableState;
  unsigned long lastChangeTime;
};

ButtonData button1 = {
  BUTTON_1_PIN,
  1,
  HIGH,
  HIGH,
  0
};

ButtonData button2 = {
  BUTTON_2_PIN,
  2,
  HIGH,
  HIGH,
  0
};

void coinPulseISR();
void updateCoinReceiver();
void processCoin(byte pulses);
void printCoinReport(byte coinValue);

void updateButtons();
void updateButtonLock();
bool checkButtonPress(ButtonData &button);
void resetButtonDebounce();
void handleItemSelection(byte itemNumber);

void dispenseItem(
  Servo &motor,
  byte itemNumber,
  int &currentPosition
);

void moveServoSmooth(
  Servo &motor,
  int startAngle,
  int targetAngle,
  int &currentPosition,
  byte progressStart,
  byte progressEnd
);

void showItemSelected();
void showPreparing(byte progress);
void showReadyScreen();
void showCoinAccepted();
void showPaymentRequired();
void showSoldOut(byte itemNumber);
void showDisplayPage();
void updateDisplayPages();
void showChannelStock(byte channelNumber, byte stock);

void showTemporary(
  const char *line1,
  const char *line2,
  unsigned long duration
);

void updateTemporaryScreen();
void showLCD(const char *line1, const char *line2);
void centerLine(const char *input, char *output);

void setup() {
  Serial.begin(9600);

  Serial.println();
  Serial.println(F("================================"));
  Serial.println(F("VENDING MACHINE"));
  Serial.println(F("SYSTEM BOOTING"));
  Serial.println(F("================================"));

  pinMode(COIN_PIN, INPUT_PULLUP);
  pinMode(BUTTON_1_PIN, INPUT_PULLUP);
  pinMode(BUTTON_2_PIN, INPUT_PULLUP);

  Serial.println(F("COIN D2: INPUT_PULLUP"));
  Serial.println(F("SW1 D4: INPUT_PULLUP"));
  Serial.println(F("SW2 D7: INPUT_PULLUP"));
  Serial.println(F("SWITCH RELEASED = 1"));
  Serial.println(F("SWITCH PRESSED = 0"));

  lcd.begin();
  lcd.backlight();
  lcd.clear();

  Serial.println(F("LCD INITIALIZED"));

  servo1.attach(SERVO_1_PIN);
  servo2.attach(SERVO_2_PIN);

  Serial.println(F("SERVO 1 ATTACHED: D9"));
  Serial.println(F("SERVO 2 ATTACHED: D10"));

  servo1.write(SERVO_HOME_ANGLE);
  servo2.write(SERVO_HOME_ANGLE);

  servo1Position = SERVO_HOME_ANGLE;
  servo2Position = SERVO_HOME_ANGLE;

  Serial.println(F("SERVO 1 HOME: 170 DEG"));
  Serial.println(F("SERVO 2 HOME: 170 DEG"));

  button1.lastReading = digitalRead(BUTTON_1_PIN);
  button1.stableState = button1.lastReading;

  button2.lastReading = digitalRead(BUTTON_2_PIN);
  button2.stableState = button2.lastReading;

  if (
    button1.stableState == LOW ||
    button2.stableState == LOW
  ) {
    buttonsLocked = true;
  }

  attachInterrupt(
    digitalPinToInterrupt(COIN_PIN),
    coinPulseISR,
    FALLING
  );

  Serial.println(F("COIN INTERRUPT ATTACHED"));
  Serial.println(F("1 PULSE  = 1 BAHT"));
  Serial.println(F("2 PULSES = 2 BAHT"));
  Serial.println(F("5 PULSES = 5 BAHT"));
  Serial.println(F("10 PULSES = 10 BAHT"));

  Serial.print(F("PEN 1 INITIAL STOCK: "));
  Serial.println(item1Stock);

  Serial.print(F("PEN 2 INITIAL STOCK: "));
  Serial.println(item2Stock);

  showLCD(
    "VENDING MACHINE",
    "INITIALIZING..."
  );

  Serial.println(
    F("LCD: VENDING MACHINE | INITIALIZING")
  );

  delay(1200);

  showReadyScreen();

  Serial.println(F("SYSTEM BOOT COMPLETE"));
  Serial.println(F("================================"));
}

void loop() {
  updateCoinReceiver();
  updateTemporaryScreen();
  updateDisplayPages();
  updateButtonLock();
  updateButtons();
}

void coinPulseISR() {
  unsigned long currentMicros = micros();

  if (
    lastCoinEdgeMicros == 0 ||
    currentMicros - lastCoinEdgeMicros >=
    COIN_EDGE_FILTER_US
  ) {
    if (coinPulseCount < 250) {
      coinPulseCount++;
    }

    lastCoinEdgeMicros = currentMicros;
  }
}

void updateCoinReceiver() {
  static byte observedPulseCount = 0;
  static unsigned long lastPulseChangeTime = 0;

  byte pulseSnapshot;

  noInterrupts();
  pulseSnapshot = coinPulseCount;
  interrupts();

  unsigned long currentTime = millis();

  if (pulseSnapshot != observedPulseCount) {
    observedPulseCount = pulseSnapshot;
    lastPulseChangeTime = currentTime;

    Serial.print(F("COIN PULSE RECEIVED | COUNT: "));
    Serial.println(observedPulseCount);
  }

  if (
    observedPulseCount > 0 &&
    currentTime - lastPulseChangeTime >=
    COIN_FINISH_TIME_MS
  ) {
    byte completedPulses = 0;
    bool pulseGroupReady = false;

    noInterrupts();

    if (coinPulseCount == observedPulseCount) {
      completedPulses = coinPulseCount;
      coinPulseCount = 0;
      pulseGroupReady = true;
    }

    interrupts();

    if (pulseGroupReady) {
      observedPulseCount = 0;

      Serial.print(
        F("COIN PULSE GROUP COMPLETE: ")
      );
      Serial.println(completedPulses);

      processCoin(completedPulses);
    }
  }
}

void processCoin(byte pulses) {
  byte coinValue = 0;

  Serial.println(F("CHECKING COIN VALUE"));

  if (pulses == 1) {
    coinValue = 1;
    coin1Count++;
  }
  else if (pulses == 2) {
    coinValue = 2;
    coin2Count++;
  }
  else if (pulses == 5) {
    coinValue = 5;
    coin5Count++;
  }
  else if (pulses == 10) {
    coinValue = 10;
    coin10Count++;
  }
  else {
    Serial.print(F("COIN NOT VALID | PULSES: "));
    Serial.println(pulses);

    showTemporary(
      "COIN NOT VALID",
      "PLEASE TRY AGAIN",
      1500
    );

    return;
  }

  Serial.print(F("COIN ACCEPTED: "));
  Serial.print(coinValue);
  Serial.println(F(" BAHT"));

  Serial.print(F("BALANCE BEFORE: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  balance += coinValue;
  totalReceived += coinValue;

  Serial.print(F("BALANCE AFTER: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  showCoinAccepted();
  printCoinReport(coinValue);
}

void printCoinReport(byte coinValue) {
  Serial.println(F("--------------------------------"));

  Serial.print(F("LATEST COIN: "));
  Serial.print(coinValue);
  Serial.println(F(" BAHT"));

  Serial.print(F("1 BAHT COINS: "));
  Serial.println(coin1Count);

  Serial.print(F("2 BAHT COINS: "));
  Serial.println(coin2Count);

  Serial.print(F("5 BAHT COINS: "));
  Serial.println(coin5Count);

  Serial.print(F("10 BAHT COINS: "));
  Serial.println(coin10Count);

  Serial.print(F("TOTAL RECEIVED: "));
  Serial.print(totalReceived);
  Serial.println(F(" BAHT"));

  Serial.print(F("CURRENT BALANCE: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  Serial.println(F("--------------------------------"));
}

void updateButtons() {
  if (systemBusy || buttonsLocked) {
    return;
  }

  if (checkButtonPress(button1)) {
    handleItemSelection(1);
    return;
  }

  if (checkButtonPress(button2)) {
    handleItemSelection(2);
    return;
  }
}

bool checkButtonPress(ButtonData &button) {
  bool currentReading = digitalRead(button.pin);
  unsigned long currentTime = millis();

  if (currentReading != button.lastReading) {
    button.lastReading = currentReading;
    button.lastChangeTime = currentTime;
  }

  if (
    currentTime - button.lastChangeTime >=
    BUTTON_DEBOUNCE_MS &&
    currentReading != button.stableState
  ) {
    button.stableState = currentReading;

    Serial.print(F("SW"));
    Serial.print(button.number);

    if (button.stableState == LOW) {
      Serial.println(F(" PRESSED | VALUE: 0"));
      return true;
    }
    else {
      Serial.println(F(" RELEASED | VALUE: 1"));
    }
  }

  return false;
}

void updateButtonLock() {
  if (!buttonsLocked) {
    return;
  }

  bool button1Released =
    digitalRead(BUTTON_1_PIN) == HIGH;

  bool button2Released =
    digitalRead(BUTTON_2_PIN) == HIGH;

  if (button1Released && button2Released) {
    if (buttonReleaseStart == 0) {
      buttonReleaseStart = millis();
    }

    if (
      millis() - buttonReleaseStart >=
      BUTTON_RELEASE_MS
    ) {
      buttonsLocked = false;
      buttonReleaseStart = 0;

      resetButtonDebounce();

      Serial.println(
        F("BUTTONS RELEASED | SYSTEM UNLOCKED")
      );
    }
  }
  else {
    buttonReleaseStart = 0;
  }
}

void resetButtonDebounce() {
  button1.lastReading = HIGH;
  button1.stableState = HIGH;
  button1.lastChangeTime = millis();

  button2.lastReading = HIGH;
  button2.stableState = HIGH;
  button2.lastChangeTime = millis();
}

void handleItemSelection(byte itemNumber) {
  byte *selectedStock;

  if (itemNumber == 1) {
    selectedStock = &item1Stock;
  }
  else {
    selectedStock = &item2Stock;
  }

  Serial.println(F("--------------------------------"));

  Serial.print(F("ITEM SELECTED: "));
  Serial.println(itemNumber);

  Serial.print(F("CHECKING BALANCE: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  Serial.print(F("PEN STOCK BEFORE SALE: "));
  Serial.println(*selectedStock);

  if (*selectedStock == 0) {
    Serial.print(F("SALE DENIED | PEN "));
    Serial.print(itemNumber);
    Serial.println(F(" SOLD OUT"));

    showSoldOut(itemNumber);
    return;
  }

  if (balance < ITEM_PRICE) {
    Serial.println(F("PAYMENT DENIED"));

    Serial.print(F("MISSING MONEY: "));
    Serial.print(ITEM_PRICE - balance);
    Serial.println(F(" BAHT"));

    showPaymentRequired();
    return;
  }

  Serial.println(F("PAYMENT APPROVED"));

  Serial.print(F("BALANCE BEFORE SALE: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  balance -= ITEM_PRICE;

  Serial.print(F("PRICE DEDUCTED: "));
  Serial.print(ITEM_PRICE);
  Serial.println(F(" BAHT"));

  Serial.print(F("BALANCE LEFT: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  (*selectedStock)--;

  Serial.print(F("PEN "));
  Serial.print(itemNumber);
  Serial.print(F(" STOCK LEFT: "));
  Serial.println(*selectedStock);

  if (itemNumber == 1) {
    dispenseItem(
      servo1,
      1,
      servo1Position
    );
  }
  else {
    dispenseItem(
      servo2,
      2,
      servo2Position
    );
  }
}

void dispenseItem(
  Servo &motor,
  byte itemNumber,
  int &currentPosition
) {
  systemBusy = true;
  temporaryScreenActive = false;

  showItemSelected();

  Serial.print(F("ITEM "));
  Serial.print(itemNumber);
  Serial.println(F(" SELECTED"));

  Serial.println(F("PREPARING ITEM"));
  Serial.println(F("SYSTEM BUSY: BUTTONS LOCKED"));

  delay(SELECTED_SCREEN_MS);

  showPreparing(0);

  Serial.print(F("SERVO "));
  Serial.print(itemNumber);
  Serial.print(F(" MOVING: "));
  Serial.print(currentPosition);
  Serial.print(F(" -> "));
  Serial.println(SERVO_SELL_ANGLE);

  moveServoSmooth(
    motor,
    currentPosition,
    SERVO_SELL_ANGLE,
    currentPosition,
    0,
    50
  );

  Serial.print(F("SERVO "));
  Serial.print(itemNumber);
  Serial.print(F(" REACHED: "));
  Serial.println(SERVO_SELL_ANGLE);

  showPreparing(50);

  Serial.print(F("SERVO "));
  Serial.print(itemNumber);
  Serial.print(F(" HOLD: "));
  Serial.print(SERVO_HOLD_MS);
  Serial.println(F(" MS"));

  delay(SERVO_HOLD_MS);

  Serial.print(F("SERVO "));
  Serial.print(itemNumber);
  Serial.print(F(" RETURNING: "));
  Serial.print(currentPosition);
  Serial.print(F(" -> "));
  Serial.println(SERVO_HOME_ANGLE);

  moveServoSmooth(
    motor,
    currentPosition,
    SERVO_HOME_ANGLE,
    currentPosition,
    50,
    100
  );

  currentPosition = SERVO_HOME_ANGLE;

  Serial.print(F("SERVO "));
  Serial.print(itemNumber);
  Serial.print(F(" HOME POSITION: "));
  Serial.println(SERVO_HOME_ANGLE);

  systemBusy = false;
  buttonsLocked = true;
  buttonReleaseStart = 0;

  Serial.print(F("ITEM "));
  Serial.print(itemNumber);
  Serial.println(F(" DELIVERED"));

  Serial.println(F("SALE COMPLETE"));

  Serial.print(F("BALANCE LEFT: "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));

  if (itemNumber == 1) {
    showTemporary(
      "PLEASE TAKE PEN",
      "FROM CHANNEL ONE",
      2000
    );
  }
  else {
    showTemporary(
      "PLEASE TAKE PEN",
      "FROM CHANNEL TWO",
      2000
    );
  }

  Serial.print(F("LCD: TAKE PEN "));
  Serial.print(itemNumber);
  Serial.print(F(" | PEN 1: "));
  Serial.print(item1Stock);
  Serial.print(F(" | PEN 2: "));
  Serial.println(item2Stock);

  Serial.println(F("--------------------------------"));
}

void moveServoSmooth(
  Servo &motor,
  int startAngle,
  int targetAngle,
  int &currentPosition,
  byte progressStart,
  byte progressEnd
) {
  if (startAngle == targetAngle) {
    motor.write(targetAngle);
    currentPosition = targetAngle;
    showPreparing(progressEnd);
    return;
  }

  int direction =
    targetAngle > startAngle ? 1 : -1;

  int totalDistance =
    abs(targetAngle - startAngle);

  for (
    int angle = startAngle;
    ;
    angle += direction
  ) {
    motor.write(angle);
    currentPosition = angle;

    int travelledDistance =
      abs(angle - startAngle);

    byte progress =
      progressStart +
      (
        (long)travelledDistance *
        (progressEnd - progressStart)
      ) /
      totalDistance;

    showPreparing(progress);

    if (angle == targetAngle) {
      break;
    }

    delay(SERVO_STEP_DELAY_MS);
  }
}

void showItemSelected() {
  showLCD(
    "ITEM SELECTED",
    "PREPARING..."
  );
}

void showPreparing(byte progress) {
  char progressBar[17];

  byte filledBlocks =
    ((unsigned int)progress * 14) / 100;

  progressBar[0] = '[';

  for (byte i = 0; i < 14; i++) {
    if (i < filledBlocks) {
      progressBar[i + 1] = '>';
    }
    else {
      progressBar[i + 1] = ' ';
    }
  }

  progressBar[15] = ']';
  progressBar[16] = '\0';

  showLCD(
    "PREPARING ITEM",
    progressBar
  );
}

void showCoinAccepted() {
  char balanceText[17];

  snprintf(
    balanceText,
    sizeof(balanceText),
    "BALANCE: %lu BAHT",
    balance
  );

  showTemporary(
    "PAYMENT ACCEPTED",
    balanceText,
    1000
  );

  Serial.print(F("LCD: PAYMENT ACCEPTED | BALANCE "));
  Serial.print(balance);
  Serial.println(F(" BAHT"));
}

void showPaymentRequired() {
  char balanceText[17];
  char addText[17];

  if (balance == 0) {
    showTemporary(
      "PAYMENT REQUIRED",
      "INSERT COIN 5B",
      1500
    );

    Serial.println(
      F("LCD: PAYMENT REQUIRED | INSERT COIN 5B")
    );

    return;
  }

  unsigned long missingMoney =
    ITEM_PRICE - balance;

  snprintf(
    balanceText,
    sizeof(balanceText),
    "BALANCE: %lu BAHT",
    balance
  );

  snprintf(
    addText,
    sizeof(addText),
    "ADD %lu BAHT",
    missingMoney
  );

  showTemporary(
    balanceText,
    addText,
    1500
  );

  Serial.print(F("LCD: BALANCE "));
  Serial.print(balance);
  Serial.print(F(" BAHT | ADD "));
  Serial.print(missingMoney);
  Serial.println(F(" BAHT"));
}

void showSoldOut(byte itemNumber) {
  if (item1Stock == 0 && item2Stock == 0) {
    showTemporary(
      "PENS SOLD OUT",
      "SERVICE NEEDED",
      2000
    );

    Serial.println(
      F("LCD: MACHINE SOLD OUT | SERVICE NEEDED")
    );

    return;
  }

  if (itemNumber == 1) {
    showTemporary(
      "PEN CHANNEL ONE",
      "PENS SOLD OUT",
      1500
    );

    Serial.println(
      F("LCD: PEN 1 SOLD OUT | SELECT PEN 2")
    );
  }
  else {
    showTemporary(
      "PEN CHANNEL TWO",
      "PENS SOLD OUT",
      1500
    );

    Serial.println(
      F("LCD: PEN 2 SOLD OUT | SELECT PEN 1")
    );
  }
}

void showReadyScreen() {
  temporaryScreenActive = false;
  displayPage = 0;
  lastDisplayPageChange = millis();

  if (item1Stock == 0 && item2Stock == 0) {
    showLCD(
      "VENDING MACHINE",
      "SOLD OUT"
    );

    Serial.println(F("SYSTEM READY | ALL PENS SOLD OUT"));
    return;
  }

  showDisplayPage();

  Serial.print(F("SYSTEM READY | BALANCE: "));
  Serial.print(balance);
  Serial.print(F(" BAHT | PEN 1: "));
  Serial.print(item1Stock);
  Serial.print(F(" | PEN 2: "));
  Serial.println(item2Stock);
}

void showDisplayPage() {
  char balanceText[17];
  char addText[17];

  switch (displayPage) {
    case 0:
      if (balance == 0) {
        showLCD(
          "VENDING MACHINE",
          "INSERT COIN 5B"
        );
      }
      else if (balance < ITEM_PRICE) {
        unsigned long missingMoney =
          ITEM_PRICE - balance;

        snprintf(
          balanceText,
          sizeof(balanceText),
          "BALANCE: %lu BAHT",
          balance
        );

        snprintf(
          addText,
          sizeof(addText),
          "ADD %lu BAHT",
          missingMoney
        );

        showLCD(
          balanceText,
          addText
        );
      }
      else {
        showLCD(
          "SELECT YOUR ITEM",
          "PRESS A BUTTON"
        );
      }
      break;

    case 1:
      showChannelStock(
        1,
        item1Stock
      );
      break;

    case 2:
      showChannelStock(
        2,
        item2Stock
      );
      break;

    default:
      displayPage = 0;
      showLCD(
        "VENDING MACHINE",
        "INSERT COIN 5B"
      );
      break;
  }
}

void updateDisplayPages() {
  if (
    temporaryScreenActive ||
    systemBusy ||
    (item1Stock == 0 && item2Stock == 0)
  ) {
    return;
  }

  if (
    millis() - lastDisplayPageChange <
    DISPLAY_PAGE_TIME_MS
  ) {
    return;
  }

  lastDisplayPageChange = millis();
  displayPage++;

  if (displayPage > 2) {
    displayPage = 0;
  }

  showDisplayPage();
}

void showChannelStock(
  byte channelNumber,
  byte stock
) {
  char stockText[17];

  if (stock == 0) {
    strcpy(
      stockText,
      "PENS SOLD OUT"
    );
  }
  else {
    snprintf(
      stockText,
      sizeof(stockText),
      "PENS LEFT: %u",
      stock
    );
  }

  switch (channelNumber) {
    case 1:
      showLCD(
        "PEN CHANNEL ONE",
        stockText
      );
      break;

    case 2:
      showLCD(
        "PEN CHANNEL TWO",
        stockText
      );
      break;

    default:
      showLCD(
        "PEN CHANNEL",
        "NOT AVAILABLE"
      );
      break;
  }
}

void showTemporary(
  const char *line1,
  const char *line2,
  unsigned long duration
) {
  showLCD(
    line1,
    line2
  );

  temporaryScreenActive = true;
  temporaryScreenUntil =
    millis() + duration;
}

void updateTemporaryScreen() {
  if (!temporaryScreenActive) {
    return;
  }

  if (
    (long)(millis() - temporaryScreenUntil) >= 0
  ) {
    temporaryScreenActive = false;
    showReadyScreen();
  }
}

void showLCD(
  const char *line1,
  const char *line2
) {
  char centeredLine1[17];
  char centeredLine2[17];

  centerLine(
    line1,
    centeredLine1
  );

  centerLine(
    line2,
    centeredLine2
  );

  if (
    strcmp(centeredLine1, previousLine1) != 0
  ) {
    lcd.setCursor(0, 0);
    lcd.print(centeredLine1);
    strcpy(previousLine1, centeredLine1);
  }

  if (
    strcmp(centeredLine2, previousLine2) != 0
  ) {
    lcd.setCursor(0, 1);
    lcd.print(centeredLine2);
    strcpy(previousLine2, centeredLine2);
  }
}

void centerLine(
  const char *input,
  char *output
) {
  byte inputLength = strlen(input);

  if (inputLength > 16) {
    inputLength = 16;
  }

  for (byte i = 0; i < 16; i++) {
    output[i] = ' ';
  }

  byte startPosition =
    (16 - inputLength) / 2;

  for (byte i = 0; i < inputLength; i++) {
    output[startPosition + i] = input[i];
  }

  output[16] = '\0';
}
