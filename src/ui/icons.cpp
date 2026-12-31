#include "ui/icons.h"

#include <wrl/client.h>
#include <algorithm>
#include <cmath>

using Microsoft::WRL::ComPtr;
using PortPeekCore::UiIconId;

namespace PortPeekUi {

namespace {

struct IconCtx {
    ID2D1RenderTarget* rt;
    ID2D1Factory* factory;
    ID2D1Brush* brush;
    ID2D1StrokeStyle* stroke;
    float ox;
    float oy;
    float s;
    float sw;

    D2D1_POINT_2F Pt(float x, float y) const {
        return D2D1::Point2F(ox + x * s, oy + y * s);
    }

    void Line(float x1, float y1, float x2, float y2) const {
        rt->DrawLine(Pt(x1, y1), Pt(x2, y2), brush, sw, stroke);
    }

    void Rect(float x, float y, float w, float h, float rx = 0.0f) const {
        D2D1_RECT_F r = D2D1::RectF(ox + x * s, oy + y * s, ox + (x + w) * s, oy + (y + h) * s);
        if (rx > 0.0f) {
            rt->DrawRoundedRectangle(D2D1::RoundedRect(r, rx * s, rx * s), brush, sw, stroke);
        } else {
            rt->DrawRectangle(r, brush, sw, stroke);
        }
    }

    void Circle(float cx, float cy, float r) const {
        rt->DrawEllipse(D2D1::Ellipse(Pt(cx, cy), r * s, r * s), brush, sw, stroke);
    }

    void FillCircle(float cx, float cy, float r) const {
        rt->FillEllipse(D2D1::Ellipse(Pt(cx, cy), r * s, r * s), brush);
    }

    void Polyline(std::initializer_list<D2D1_POINT_2F> pts, bool closed = false, bool fill = false) const {
        if (pts.size() < 2 || !factory) return;
        ComPtr<ID2D1PathGeometry> path;
        if (FAILED(factory->CreatePathGeometry(&path))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(&sink))) return;
        auto it = pts.begin();
        sink->BeginFigure(Pt(it->x, it->y), fill ? D2D1_FIGURE_BEGIN_FILLED : D2D1_FIGURE_BEGIN_HOLLOW);
        ++it;
        for (; it != pts.end(); ++it) {
            sink->AddLine(Pt(it->x, it->y));
        }
        sink->EndFigure(closed ? D2D1_FIGURE_END_CLOSED : D2D1_FIGURE_END_OPEN);
        if (SUCCEEDED(sink->Close())) {
            if (fill) rt->FillGeometry(path.Get(), brush);
            else rt->DrawGeometry(path.Get(), brush, sw, stroke);
        }
    }

    void Arc(float cx, float cy, float r, float startDeg, float sweepDeg) const {
        if (!factory) return;
        const float pi = 3.14159265f;
        const float a0 = startDeg * pi / 180.0f;
        const float a1 = (startDeg + sweepDeg) * pi / 180.0f;
        D2D1_POINT_2F p0 = Pt(cx + std::cos(a0) * r, cy + std::sin(a0) * r);
        D2D1_POINT_2F p1 = Pt(cx + std::cos(a1) * r, cy + std::sin(a1) * r);
        ComPtr<ID2D1PathGeometry> path;
        if (FAILED(factory->CreatePathGeometry(&path))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(path->Open(&sink))) return;
        sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
        D2D1_ARC_SEGMENT seg{};
        seg.point = p1;
        seg.size = D2D1::SizeF(r * s, r * s);
        seg.sweepDirection = sweepDeg >= 0 ? D2D1_SWEEP_DIRECTION_CLOCKWISE : D2D1_SWEEP_DIRECTION_COUNTER_CLOCKWISE;
        seg.arcSize = std::fabs(sweepDeg) > 180.0f ? D2D1_ARC_SIZE_LARGE : D2D1_ARC_SIZE_SMALL;
        sink->AddArc(seg);
        sink->EndFigure(D2D1_FIGURE_END_OPEN);
        if (SUCCEEDED(sink->Close())) {
            rt->DrawGeometry(path.Get(), brush, sw, stroke);
        }
    }
};

} // namespace

void DrawVectorIcon(
    ID2D1RenderTarget* rt,
    ID2D1Factory* factory,
    UiIconId icon,
    const D2D1_RECT_F& bounds,
    ID2D1Brush* brush,
    float strokeWidth) {
    if (!rt || !factory || !brush || icon == UiIconId::None) return;

    const float w = bounds.right - bounds.left;
    const float h = bounds.bottom - bounds.top;
    const float size = std::min(w, h);
    if (size <= 1.0f) return;

    static ComPtr<ID2D1StrokeStyle> s_roundStroke;
    static ID2D1Factory* s_strokeFactory = nullptr;
    if (!s_roundStroke || s_strokeFactory != factory) {
        s_roundStroke.Reset();
        s_strokeFactory = factory;
        D2D1_STROKE_STYLE_PROPERTIES props = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND);
        factory->CreateStrokeStyle(props, nullptr, 0, &s_roundStroke);
    }

    IconCtx c{
        rt, factory, brush, s_roundStroke.Get(),
        bounds.left + (w - size) * 0.5f,
        bounds.top + (h - size) * 0.5f,
        size / 24.0f,
        strokeWidth
    };

    switch (icon) {
    case UiIconId::BrandLogo: {
        // Stylized PortPeek monochrome mark matching appicon.png:
        // three speed bars left + rounded P + ">_" inside bowl.
        c.Line(3.2f, 8.2f, 6.2f, 8.2f);
        c.Line(2.2f, 12.0f, 6.2f, 12.0f);
        c.Line(3.2f, 15.8f, 6.2f, 15.8f);
        // P stem and bowl
        c.Line(9.5f, 20.0f, 9.5f, 5.2f);
        c.Line(9.5f, 5.2f, 15.2f, 5.2f);
        c.Arc(15.2f, 10.1f, 4.9f, -90.0f, 180.0f);
        c.Line(15.2f, 15.0f, 12.0f, 15.0f);
        // ">_" prompt glyph
        c.Polyline({ {12.4f, 8.3f}, {14.6f, 10.1f}, {12.4f, 11.9f} });
        c.Line(15.5f, 12.0f, 17.8f, 12.0f);
        break;
    }
    case UiIconId::Search:
        c.Circle(10.8f, 10.8f, 6.3f);
        c.Line(15.4f, 15.4f, 20.0f, 20.0f);
        break;
    case UiIconId::Refresh:
        c.Arc(12.0f, 12.0f, 7.2f, -45.0f, 285.0f);
        c.Polyline({ {14.2f, 4.4f}, {17.3f, 7.2f}, {13.7f, 8.2f} });
        break;
    case UiIconId::Settings:
        c.Circle(12.0f, 12.0f, 3.0f);
        c.Circle(12.0f, 12.0f, 6.6f);
        for (int i = 0; i < 8; ++i) {
            const float a = static_cast<float>(i) * 3.14159265f / 4.0f;
            c.Line(12.0f + std::cos(a) * 6.8f, 12.0f + std::sin(a) * 6.8f,
                   12.0f + std::cos(a) * 9.0f, 12.0f + std::sin(a) * 9.0f);
        }
        break;
    case UiIconId::Back:
        c.Line(19.0f, 12.0f, 6.0f, 12.0f);
        c.Polyline({ {11.0f, 6.5f}, {5.5f, 12.0f}, {11.0f, 17.5f} });
        break;
    case UiIconId::Close:
        c.Line(6.5f, 6.5f, 17.5f, 17.5f);
        c.Line(17.5f, 6.5f, 6.5f, 17.5f);
        break;
    case UiIconId::More:
        c.FillCircle(5.5f, 12.0f, 1.45f);
        c.FillCircle(12.0f, 12.0f, 1.45f);
        c.FillCircle(18.5f, 12.0f, 1.45f);
        break;
    case UiIconId::Copy:
        c.Rect(9.0f, 9.0f, 10.5f, 10.5f, 2.0f);
        c.Polyline({ {5.5f, 15.0f}, {4.5f, 15.0f}, {4.5f, 5.5f}, {14.0f, 5.5f}, {14.0f, 6.5f} });
        break;
    case UiIconId::OpenExternal:
        c.Polyline({ {14.0f, 4.5f}, {19.5f, 4.5f}, {19.5f, 10.0f} });
        c.Line(19.2f, 4.8f, 10.5f, 13.5f);
        c.Polyline({ {17.5f, 13.5f}, {17.5f, 18.5f}, {5.5f, 18.5f}, {5.5f, 6.5f}, {10.5f, 6.5f} });
        break;
    case UiIconId::Browser:
        c.Circle(12.0f, 12.0f, 8.0f);
        c.Line(4.2f, 12.0f, 19.8f, 12.0f);
        rt->DrawEllipse(D2D1::Ellipse(c.Pt(12.0f, 12.0f), 3.4f * c.s, 8.0f * c.s), c.brush, c.sw, c.stroke);
        break;
    case UiIconId::Terminal:
        c.Rect(3.5f, 4.5f, 17.0f, 15.0f, 2.5f);
        c.Polyline({ {7.5f, 9.5f}, {10.5f, 12.0f}, {7.5f, 14.5f} });
        c.Line(12.5f, 14.5f, 16.0f, 14.5f);
        break;
    case UiIconId::Folder:
        c.Polyline({ {3.5f, 7.0f}, {3.5f, 18.0f}, {20.5f, 18.0f}, {20.5f, 8.5f}, {11.8f, 8.5f}, {9.8f, 6.0f}, {4.5f, 6.0f} }, true);
        break;
    case UiIconId::Pin:
        c.Line(12.0f, 14.5f, 12.0f, 20.0f);
        c.Polyline({ {7.0f, 14.5f}, {17.0f, 14.5f}, {15.2f, 10.5f}, {15.2f, 5.5f}, {16.2f, 4.5f}, {7.8f, 4.5f}, {8.8f, 5.5f}, {8.8f, 10.5f} }, true);
        break;
    case UiIconId::PinFilled:
        c.Line(12.0f, 14.5f, 12.0f, 20.0f);
        c.Polyline({ {7.0f, 14.5f}, {17.0f, 14.5f}, {15.2f, 10.5f}, {15.2f, 5.5f}, {16.2f, 4.5f}, {7.8f, 4.5f}, {8.8f, 5.5f}, {8.8f, 10.5f} }, true, true);
        break;
    case UiIconId::Device:
        c.Rect(6.5f, 3.5f, 11.0f, 17.0f, 2.2f);
        c.Line(10.5f, 17.5f, 13.5f, 17.5f);
        break;
    case UiIconId::QrCode:
        c.Rect(4.0f, 4.0f, 6.2f, 6.2f, 1.0f);
        c.Rect(13.8f, 4.0f, 6.2f, 6.2f, 1.0f);
        c.Rect(4.0f, 13.8f, 6.2f, 6.2f, 1.0f);
        c.Line(14.0f, 14.0f, 16.5f, 14.0f);
        c.Line(19.5f, 14.0f, 19.5f, 19.5f);
        c.Line(14.0f, 19.5f, 16.5f, 19.5f);
        c.Line(14.0f, 16.8f, 14.0f, 17.0f);
        break;
    case UiIconId::Network:
        c.Arc(12.0f, 17.5f, 10.0f, -135.0f, 90.0f);
        c.Arc(12.0f, 17.5f, 6.2f, -135.0f, 90.0f);
        c.FillCircle(12.0f, 17.8f, 1.5f);
        break;
    case UiIconId::Tunnel:
        c.Circle(12.0f, 12.0f, 8.0f);
        c.Line(4.5f, 9.2f, 19.5f, 9.2f);
        c.Line(4.5f, 14.8f, 19.5f, 14.8f);
        c.Line(12.0f, 4.0f, 12.0f, 20.0f);
        break;
    case UiIconId::Process:
        c.Rect(4.0f, 4.0f, 16.0f, 16.0f, 2.5f);
        c.Line(4.0f, 9.5f, 20.0f, 9.5f);
        c.FillCircle(7.0f, 6.8f, 0.9f);
        c.FillCircle(10.0f, 6.8f, 0.9f);
        break;
    case UiIconId::Memory:
        c.Rect(3.5f, 7.0f, 17.0f, 9.5f, 1.5f);
        c.Line(7.5f, 7.0f, 7.5f, 16.5f);
        c.Line(12.0f, 7.0f, 12.0f, 16.5f);
        c.Line(16.5f, 7.0f, 16.5f, 16.5f);
        c.Line(6.0f, 16.5f, 6.0f, 19.0f);
        c.Line(12.0f, 16.5f, 12.0f, 19.0f);
        c.Line(18.0f, 16.5f, 18.0f, 19.0f);
        break;
    case UiIconId::Cpu:
        c.Rect(6.5f, 6.5f, 11.0f, 11.0f, 1.8f);
        c.Rect(9.5f, 9.5f, 5.0f, 5.0f, 0.6f);
        for (float p : { 9.0f, 15.0f }) {
            c.Line(p, 3.5f, p, 6.5f);
            c.Line(p, 17.5f, p, 20.5f);
            c.Line(3.5f, p, 6.5f, p);
            c.Line(17.5f, p, 20.5f, p);
        }
        break;
    case UiIconId::Info:
        c.Circle(12.0f, 12.0f, 8.2f);
        c.Line(12.0f, 11.2f, 12.0f, 16.0f);
        c.FillCircle(12.0f, 8.0f, 1.0f);
        break;
    case UiIconId::Warning:
        c.Polyline({ {12.0f, 4.0f}, {20.5f, 19.0f}, {3.5f, 19.0f} }, true);
        c.Line(12.0f, 9.5f, 12.0f, 13.8f);
        c.FillCircle(12.0f, 16.4f, 0.95f);
        break;
    case UiIconId::Error:
        c.Circle(12.0f, 12.0f, 8.2f);
        c.Line(9.0f, 9.0f, 15.0f, 15.0f);
        c.Line(15.0f, 9.0f, 9.0f, 15.0f);
        break;
    case UiIconId::DevTools:
    case UiIconId::Code:
        c.Polyline({ {8.2f, 7.5f}, {3.8f, 12.0f}, {8.2f, 16.5f} });
        c.Polyline({ {15.8f, 7.5f}, {20.2f, 12.0f}, {15.8f, 16.5f} });
        c.Line(13.2f, 5.8f, 10.8f, 18.2f);
        break;
    case UiIconId::Keyboard:
        c.Rect(3.0f, 6.0f, 18.0f, 12.0f, 2.2f);
        for (float x : { 6.5f, 10.0f, 13.5f, 17.0f }) c.FillCircle(x, 10.0f, 0.75f);
        c.Line(7.5f, 14.0f, 16.5f, 14.0f);
        break;
    case UiIconId::Stop:
        c.Rect(5.5f, 5.5f, 13.0f, 13.0f, 2.4f);
        break;
    case UiIconId::Restart:
        c.Arc(12.0f, 12.0f, 7.2f, 135.0f, 280.0f);
        c.Polyline({ {9.8f, 4.4f}, {6.8f, 7.2f}, {10.4f, 8.2f} });
        break;
    case UiIconId::RotateDevice:
        // Distinct phone-rotation icon: small portrait screen + landscape L-corner + curved swap arrow.
        c.Rect(4.0f, 7.5f, 8.2f, 12.5f, 1.6f);
        c.Line(7.0f, 17.6f, 9.2f, 17.6f);
        c.Arc(13.0f, 11.0f, 6.8f, -95.0f, 92.0f);
        c.Polyline({ {17.4f, 8.6f}, {19.8f, 11.0f}, {21.2f, 7.8f} });
        break;
    case UiIconId::ChevronRight:
        c.Polyline({ {9.2f, 6.2f}, {15.0f, 12.0f}, {9.2f, 17.8f} });
        break;
    case UiIconId::ChevronDown:
        c.Polyline({ {6.2f, 9.2f}, {12.0f, 15.0f}, {17.8f, 9.2f} });
        break;
    case UiIconId::Check:
        c.Polyline({ {5.2f, 12.5f}, {9.8f, 17.0f}, {19.0f, 7.2f} });
        break;
    case UiIconId::Book:
        c.Polyline({ {4.5f, 5.5f}, {12.0f, 7.0f}, {19.5f, 5.5f}, {19.5f, 18.5f}, {12.0f, 20.0f}, {4.5f, 18.5f} }, true);
        c.Line(12.0f, 7.0f, 12.0f, 20.0f);
        break;
    case UiIconId::Layers:
        c.Polyline({ {12.0f, 4.2f}, {20.2f, 8.6f}, {12.0f, 13.0f}, {3.8f, 8.6f} }, true);
        c.Polyline({ {3.8f, 12.4f}, {12.0f, 16.8f}, {20.2f, 12.4f} });
        c.Polyline({ {3.8f, 16.2f}, {12.0f, 20.2f}, {20.2f, 16.2f} });
        break;
    default:
        break;
    }
}

} // namespace PortPeekUi
