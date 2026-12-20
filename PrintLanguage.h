#pragma once
#include <stdint.h>
namespace mobileprint {
enum class OutputLanguage : uint8_t { None, Pcl5, PclXL, PostScript };
inline const char* outputLanguageName(OutputLanguage language) {
  switch(language) {
    case OutputLanguage::Pcl5: return "PCL 5";
    case OutputLanguage::PclXL: return "PCL XL";
    case OutputLanguage::PostScript: return "PostScript";
    default: return "None";
  }
}
}

