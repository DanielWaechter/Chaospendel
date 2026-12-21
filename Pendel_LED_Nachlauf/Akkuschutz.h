#pragma once

// Richtwerte in mV unter Last, keine kalibrierte Prozentanzeige.
struct Akkuschutz {
  static constexpr int SCHLAF = 3400, AUS = 3550, DIMMEN = 3650, FREI = 3750;
  bool gesperrt = false, gedimmt = false;
  unsigned int erholt = 0;

  void pruefen(int mv) {
    if (mv <= AUS) gesperrt = true;
    if (mv <= DIMMEN) gedimmt = true;
    if (mv < FREI) erholt = 0;
    else if (erholt < 10) ++erholt;
    if (erholt == 10) gesperrt = gedimmt = false;
  }

  int helligkeit(int wunsch) const {
    return gesperrt ? 0 : gedimmt ? wunsch / 2 : wunsch;
  }
};
