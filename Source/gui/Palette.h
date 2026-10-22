#pragma once

#include <juce_graphics/juce_graphics.h>

/** All =M= colours live here. To match the #mixedbyandrea logo exactly,
    change these hex values (0xAARRGGBB) and rebuild - nothing else needs editing. */
namespace Palette
{
    inline const juce::Colour background { 0xff0b0b0d };  // near-black
    inline const juce::Colour panel      { 0xff16161a };
    inline const juce::Colour panelLight { 0xff222228 };
    inline const juce::Colour outline    { 0xff2e2e36 };

    inline const juce::Colour accent     { 0xffd4af37 };  // logo gold
    inline const juce::Colour accentDim  { 0xff8a7330 };
    inline const juce::Colour accent2    { 0xffb87333 };  // copper, used for gain reduction

    inline const juce::Colour text       { 0xfff2efe8 };  // warm white
    inline const juce::Colour textDim    { 0xff8d8a83 };

    inline const juce::Colour meterLow   { 0xffd4af37 };
    inline const juce::Colour meterHigh  { 0xffe5484d };
}
