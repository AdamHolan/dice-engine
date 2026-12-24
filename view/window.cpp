#include "draw.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <iostream>
#include <memory>

namespace {
using namespace view;

Action keyboard(KeySym key) {
    switch (key) {
    case XK_1: return Action::Plan;
    case XK_2: return Action::Tiles;
    case XK_3: return Action::Trace;
    case XK_Tab: return Action::Switch;
    case XK_Left: return Action::Previous;
    case XK_Right: return Action::Next;
    case XK_d: return Action::Distance;
    default: return Action::Idle;
    }
}

// Borrow the canvas for one upload. XPutImage copies the data before returning.
void present(Display* d, Window window, Canvas frame) {
    int screen = DefaultScreen(d);
    auto* image = XCreateImage(d, DefaultVisual(d,screen), DefaultDepth(d,screen),
                               ZPixmap, 0, nullptr, frame.width, frame.height, 32, 0);
    if (!image) throw std::runtime_error("Cannot create X11 image");
    if (image->bits_per_pixel != 32 || image->red_mask != 0xff0000 ||
        image->green_mask != 0xff00 || image->blue_mask != 0xff) {
        XDestroyImage(image);
        throw std::runtime_error("View requires a standard 24-bit RGB desktop");
    }
    image->byte_order = __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ ? LSBFirst : MSBFirst;
    image->data = reinterpret_cast<char*>(frame.pixels.data());
    XPutImage(d,window,DefaultGC(d,screen),image,0,0,0,0,frame.width,frame.height);
    image->data = nullptr;
    XDestroyImage(image);
    XFlush(d);
}

void run(Display* d, State s, bool smoke) {
    int width = 390, height = 610;
    Window window = XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,width,height,0,0,
                                        palette(s.style).paper);
    XStoreName(d,window,"DICE  /  Map studies");
    XSizeHints hints{};
    hints.flags = PMinSize;
    hints.min_width = minWidth;
    hints.min_height = minHeight;
    XSetWMNormalHints(d,window,&hints);
    Atom close = XInternAtom(d,"WM_DELETE_WINDOW",False);
    XSetWMProtocols(d,window,&close,1);
    XSelectInput(d,window,ExposureMask | StructureNotifyMask | KeyPressMask | ButtonPressMask);
    XMapWindow(d,window);
    bool done = false;
    while (!done) {
        bool dirty = false;
        do {
            XEvent event;
            XNextEvent(d,&event);
            Action action = Action::Idle;
            switch (event.type) {
            case ClientMessage:
                done = static_cast<Atom>(event.xclient.data.l[0]) == close;
                break;
            case ConfigureNotify:
                width = event.xconfigure.width;
                height = event.xconfigure.height;
                dirty = true;
                break;
            case Expose:
                dirty = true;
                break;
            case KeyPress: {
                auto key = XLookupKeysym(&event.xkey,0);
                if (key == XK_Escape || key == XK_q) done = true;
                action = keyboard(key);
                break;
            }
            case ButtonPress:
                if (event.xbutton.button == Button1)
                    action = Layout(width,height).hit(event.xbutton.x,event.xbutton.y);
                break;
            }
            if (action != Action::Idle) {
                s.apply(action);
                dirty = true;
            }
        } while (!done && XPending(d));
        if (done || !dirty) continue;
        Layout layout(std::max(width,minWidth),std::max(height,minHeight));
        present(d,window,draw(s,layout));
        if (smoke) {
            XWindowAttributes attributes{};
            XGetWindowAttributes(d,window,&attributes);
            if (attributes.map_state != IsViewable) continue;
            for (auto key : {XK_Right,XK_2,XK_Tab,XK_d,XK_Right,XK_3}) {
                s.apply(keyboard(key));
                present(d,window,draw(s,layout));
            }
            XSync(d,False);
            if (s.step != 2 || !s.distance || s.scene != 1 || s.style != Style::Trace)
                throw std::runtime_error("Smoke replay failed");
            std::cout << "X11 window mapped and all three styles uploaded, replay passed\n";
            done = true;
        }
    }
    XDestroyWindow(d,window);
}
} // namespace

int main(int argc, char** argv) try {
    view::State s;
    std::string_view arg = argc > 1 ? argv[1] : "plan";
    bool smoke = arg == "--smoke";
    if (argc > 2 || (!smoke && arg != "plan" && arg != "tiles" && arg != "trace")) {
        std::cerr << "Usage: view [plan|tiles|trace|--smoke]\n";
        return 2;
    }
    if (arg == "tiles") s.style = view::Style::Tiles;
    if (arg == "trace") s.style = view::Style::Trace;
    for (auto& example : view::examples) example.validate();
    std::unique_ptr<Display,decltype(&XCloseDisplay)> display(XOpenDisplay(nullptr), XCloseDisplay);
    if (!display) throw std::runtime_error("Cannot open the X11 display");
    run(display.get(),s,smoke);
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
