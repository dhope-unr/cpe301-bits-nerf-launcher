// Denny Hope - CPE 301 final project, Twitch Bits Nerf launcher
// OFF -> ON button (interrupt) -> IDLE -> pot turned up = primed -> ACTIVE -> 'f' fires -> back to IDLE
// pot pinned at either end = ERROR, only RESET gets out
// OFF works from any state, RESET always goes back to IDLE

#include <Wire.h>
#include <RTClib.h>
#include <LiquidCrystal.h>
#include <Servo.h>

RTC_DS1307 rtc;
LiquidCrystal lcd(48, 49, 50, 51, 52, 53);
Servo trigger;

enum State { STATE_OFF, STATE_IDLE, STATE_ACTIVE, STATE_ERROR };
State state = STATE_OFF;

// pot zones, gap between 400 and 600 so it doesn't flicker
const unsigned int PRIME_ON = 600;
const unsigned int PRIME_OFF = 400;
const unsigned int FAULT_LOW = 10;
const unsigned int FAULT_HIGH = 1013;

// PULL_ANGLE = whatever worked in test 4
const int REST_ANGLE = 0;
const int PULL_ANGLE = 90;
const unsigned long PULL_TIME = 600;

const unsigned long DISPLAY_PERIOD = 60000UL;
const unsigned long DEBOUNCE = 200;

volatile bool onFlag = false;
unsigned long onAcceptedAt = 0;

unsigned long lastDisplay = 0;
unsigned long pullStart = 0;
bool pulling = false;

// after a shot or turning on, pot has to go back down before it can prime again
bool needRearm = true;

bool lastOff = false;
bool lastReset = false;
unsigned long lastOffTime = 0;
unsigned long lastResetTime = 0;

void onButtonISR() {
  // keep it short, loop decides if it counts
  onFlag = true;
}

void uartInit() {
  // 9600 baud at 16 MHz
  UBRR0 = 103;
  UCSR0A = 0;
  UCSR0B = (1 << RXEN0) | (1 << TXEN0);
  UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
}

void uartPutChar(char c) {
  while (!(UCSR0A & (1 << UDRE0))) {}
  UDR0 = c;
}

void uartPrint(const char *s) {
  while (*s) {
    uartPutChar(*s++);
  }
}

void uartPrintNum(unsigned int n) {
  char buf[6];
  int i = 0;
  if (n == 0) {
    uartPutChar('0');
    return;
  }
  while (n > 0) {
    buf[i++] = '0' + (n % 10);
    n /= 10;
  }
  // digits came out backwards
  while (i > 0) {
    uartPutChar(buf[--i]);
  }
}

void uartPrint2(unsigned int n) {
  if (n < 10) {
    uartPutChar('0');
  }
  uartPrintNum(n);
}

bool uartHasChar() {
  return UCSR0A & (1 << RXC0);
}

char uartGetChar() {
  return UDR0;
}

void adcInit() {
  // AVcc reference, channel 0, prescaler 128
  ADMUX = (1 << REFS0);
  ADCSRB &= ~(1 << MUX5);
  ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);
}

unsigned int adcRead() {
  ADCSRA |= (1 << ADSC);
  while (ADCSRA & (1 << ADSC)) {}
  return ADC;
}

void printTime() {
  DateTime now = rtc.now();
  uartPrint2(now.hour());
  uartPutChar(':');
  uartPrint2(now.minute());
  uartPutChar(':');
  uartPrint2(now.second());
  uartPutChar(' ');
}

void logMsg(const char *msg) {
  printTime();
  uartPrint(msg);
  uartPrint("\r\n");
}

const char *stateName(State s) {
  if (s == STATE_OFF) return "OFF";
  if (s == STATE_IDLE) return "IDLE";
  if (s == STATE_ACTIVE) return "ACTIVE";
  return "ERROR";
}

void logReading(unsigned int reading) {
  printTime();
  uartPrint("Pot: ");
  uartPrintNum(reading);
  uartPrint(" (");
  uartPrint(stateName(state));
  uartPrint(")\r\n");
}

void setLeds() {
  // one LED per state, PA0 yellow, PA1 green, PA2 blue, PA3 red
  PORTA &= 0xF0;
  if (state == STATE_OFF) PORTA |= (1 << 0);
  else if (state == STATE_IDLE) PORTA |= (1 << 1);
  else if (state == STATE_ACTIVE) PORTA |= (1 << 2);
  else PORTA |= (1 << 3);
}

void showLcd(unsigned int reading) {
  lcd.clear();
  lcd.setCursor(0, 0);
  if (state == STATE_OFF) {
    lcd.print("System OFF");
    return;
  }
  if (state == STATE_IDLE) {
    if (needRearm) lcd.print("IDLE: pot down");
    else lcd.print("IDLE: not primed");
  } else if (state == STATE_ACTIVE) {
    lcd.print("ACTIVE: primed");
  } else {
    lcd.print("ERROR: Sensor");
  }
  lcd.setCursor(0, 1);
  lcd.print("Pot: ");
  lcd.print(reading);
}

void setState(State next) {
  printTime();
  uartPrint(stateName(state));
  uartPrint(" -> ");
  uartPrint(stateName(next));
  uartPrint("\r\n");

  // servo always goes back to rest on any state change
  if (pulling) {
    pulling = false;
    logMsg("Servo OFF (stopped)");
  }
  trigger.write(REST_ANGLE);

  state = next;
  setLeds();
  if (state == STATE_OFF) {
    showLcd(0);
  } else {
    showLcd(adcRead());
  }
  lastDisplay = millis();
}

// true once per press, ignores bounce
bool pressedEdge(bool pressed, bool &last, unsigned long &lastTime) {
  bool edge = pressed && !last && (millis() - lastTime > DEBOUNCE);
  if (edge) {
    lastTime = millis();
  }
  last = pressed;
  return edge;
}

void setup() {
  // LEDs on 22-25
  DDRA |= 0x0F;

  // ON on pin 2 (PE4), pull-up
  DDRE &= ~(1 << 4);
  PORTE |= (1 << 4);

  // OFF on 37 (PC0), RESET on 36 (PC1), pull-ups
  DDRC &= ~0x03;
  PORTC |= 0x03;

  uartInit();
  adcInit();

  lcd.begin(16, 2);

  trigger.attach(9);
  trigger.write(REST_ANGLE);

  if (!rtc.begin()) {
    uartPrint("RTC not found, check SDA/SCL\r\n");
  }
  if (!rtc.isrunning()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  attachInterrupt(digitalPinToInterrupt(2), onButtonISR, FALLING);

  uartPrint("Denny Hope - Twitch Bits Nerf launcher\r\n");
  state = STATE_OFF;
  setLeds();
  showLcd(0);
  logMsg("System OFF, press ON to start");
}

void loop() {
  // ON only counts in OFF
  if (onFlag) {
    onFlag = false;
    if (state == STATE_OFF) {
      onAcceptedAt = millis();
      logMsg("ON pressed");
      needRearm = true;
      setState(STATE_IDLE);
    } else if (millis() - onAcceptedAt > 500) {
      // the 500 is so bounce right after turning on doesn't spam this
      logMsg("ON pressed, already on, ignored");
    }
  }

  bool offEdge = pressedEdge(!(PINC & (1 << 0)), lastOff, lastOffTime);
  bool resetEdge = pressedEdge(!(PINC & (1 << 1)), lastReset, lastResetTime);

  if (offEdge && state != STATE_OFF) {
    logMsg("OFF pressed");
    setState(STATE_OFF);
  }
  if (resetEdge && state != STATE_OFF) {
    logMsg("RESET pressed");
    needRearm = true;
    setState(STATE_IDLE);
  }

  // nothing else runs in OFF, just toss any keys
  if (state == STATE_OFF) {
    if (uartHasChar()) uartGetChar();
    return;
  }

  unsigned int reading = adcRead();
  char key = 0;
  if (uartHasChar()) {
    key = uartGetChar();
  }

  bool fault = reading < FAULT_LOW || reading > FAULT_HIGH;

  if (state == STATE_IDLE) {
    if (fault) {
      logReading(reading);
      setState(STATE_ERROR);
    } else {
      if (needRearm && reading < PRIME_OFF) {
        needRearm = false;
        logMsg("Pot down, ready to prime");
        showLcd(reading);
      }
      if (!needRearm && reading > PRIME_ON) {
        logReading(reading);
        setState(STATE_ACTIVE);
      } else if (key == 'f') {
        logMsg("Fire request ignored, not primed");
      }
    }
  } else if (state == STATE_ACTIVE) {
    if (fault) {
      logReading(reading);
      setState(STATE_ERROR);
    } else if (pulling) {
      // done pulling, go back and wait for a re-prime
      if (millis() - pullStart >= PULL_TIME) {
        trigger.write(REST_ANGLE);
        pulling = false;
        logMsg("Servo OFF");
        needRearm = true;
        setState(STATE_IDLE);
      }
    } else if (reading < PRIME_OFF) {
      // un-primed by hand without firing
      logReading(reading);
      setState(STATE_IDLE);
    } else if (key == 'f') {
      trigger.write(PULL_ANGLE);
      pullStart = millis();
      pulling = true;
      logMsg("Fire request, Servo ON");
    }
  } else if (state == STATE_ERROR) {
    if (key == 'f') {
      logMsg("Fire request ignored, in ERROR");
    }
  }

  // every minute in IDLE, ACTIVE, and ERROR
  if (millis() - lastDisplay >= DISPLAY_PERIOD) {
    lastDisplay = millis();
    showLcd(reading);
    logReading(reading);
  }
}
