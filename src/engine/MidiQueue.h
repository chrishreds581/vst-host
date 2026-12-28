#pragma once
#include "../Common.h"

/** Short MIDI messages travelling from the MIDI threads to the audio thread.
    The audio thread never locks. Producers share a spin lock because several MIDI devices can
    call in at once. SysEx is not forwarded. */
class MidiQueue
{
public:
    bool push (const juce::MidiMessage& m) noexcept
    {
        const int size = m.getRawDataSize();
        if (size < 1 || size > 3) return false;

        const juce::SpinLock::ScopedLockType sl (producerLock);
        const auto scope = fifo.write (1);
        if (scope.blockSize1 + scope.blockSize2 == 0) return false;

        auto& slot = events[(size_t) (scope.blockSize1 > 0 ? scope.startIndex1 : scope.startIndex2)];
        slot.size = (juce::uint8) size;
        for (int i = 0; i < size; ++i) slot.data[i] = m.getRawData()[i];
        return true;
    }

    template <typename Fn> void drain (Fn&& fn) noexcept
    {
        const auto scope = fifo.read (fifo.getNumReady());
        scope.forEach ([&] (int i) { fn (events[(size_t) i].data, (int) events[(size_t) i].size); });
    }

private:
    struct Event { juce::uint8 data[3] {}; juce::uint8 size = 0; };
    static constexpr int capacity = 2048;
    juce::AbstractFifo fifo { capacity };
    std::array<Event, (size_t) capacity> events;
    juce::SpinLock producerLock;
};
