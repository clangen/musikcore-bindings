#pragma once

#include <windows.h>

class Acrylic {
public:
    Acrylic();
    ~Acrylic();
    Acrylic(const Acrylic&) = delete;
    Acrylic& operator=(const Acrylic&) = delete;
    void Apply(HWND frame, bool requested);
    bool Active() const { return active; }
    bool Available() const { return available; }

    // Native GDI controls need an opaque surface above the window backdrop.
    void Opaque(HWND child) const;
    static void ExcludeLayeredChildren(HWND frame, HDC dc);

private:
    bool active = false;
    bool available = false;
    bool initialized = false;
};
