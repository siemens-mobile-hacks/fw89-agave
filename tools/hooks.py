# SPDX-License-Identifier: MIT
"""Route user-initiated WebCore submissions and top-frame storage to FW89."""
from pathlib import Path
import re
import sys

core = Path(sys.argv[1]) / "src/src/webcore"


def hook(name, marker, declaration, code):
    path = core / name
    source = path.read_text()
    if declaration in source:
        return
    if source.count(marker) != 1:
        raise RuntimeError(f"unexpected Agave source in {name}")
    if "qjs_script" in name:
        source = source.replace('#include "Frame.h"', '#include "Frame.h"\n#include "Page.h"')
    path.write_text(declaration + "\n" + source.replace(marker, marker + "\n" + code))


hook("loader/FrameLoader.cpp", "ASSERT(formData.get());",
     'extern "C" void page_form(const char*, const char*, const char*);',
     '''    // The port owns top-level navigation, redirects and the history stack.
    KURL destination = completeURL(url.isEmpty() ? m_frame->document()->URL() : url);
    page_form(destination.url().utf8().data(), action,
              boundary.isEmpty() ? formData->flattenToString().utf8().data() : 0);
    return;''')
hook("bindings/qjs/qjs_script.cpp", "Window::storeWindow(window);",
     'extern "C" void ag_storage(void*);',
     '    if (m_frame == m_frame->page()->mainFrame()) ag_storage(m_context);')
hook("page/FrameView.cpp", "Element* elt = m_frame->document()->ownerElement();",
     '// FW89: hidden or detached frames may have an owner without a renderer.',
     '''    if (!elt->renderer() || !elt->document()->view())
        return clipRect;''')

# Limit specified sizes before inherited em/% sizes and line boxes are resolved.
# Clamp the computed size too, since zoom can increase it later.
hook("css/CSSStyleSelector.cpp",
     "void CSSStyleSelector::setFontSize(FontDescription& fontDescription, float size)\n{",
     'extern "C" float ag_font_limit(void);',
     '    size = min(size, ag_font_limit());')
hook("css/CSSStyleSelector.cpp", "float zoomedSize = specifiedSize * zoomPercent;",
     '// FW89: keep zoom within the same font ceiling.',
     '    zoomedSize = min(zoomedSize, ag_font_limit());')

# Clip only the document paint. The scrollbar still needs its entire track.
hook("../webview/ScrollViewMC.cpp",
     "documentDirtyRect.intersect(frameGeometry());\n\n\tcontext->save();",
     'extern "C" int ag_scroll_rows(int, int);',
     '''    if (!m_data->m_hasStaticBackground && !parent()) {
        int rows = ag_scroll_rows(width(), height());
        if (rows) {
            int top = rows > 0 ? height() - rows : 0;
            documentDirtyRect.intersect(IntRect(0, top, width(), rows > 0 ? rows : -rows));
            context->clip(documentDirtyRect);
        }
    }''')

# Preserve WebCore's destination in the internal request so image permission
# cannot authorize script, stylesheet or fetch requests. This header stays local.
hook("loader/loader.cpp", "request.setHTTPAccept(req->cachedResource()->accept());",
     "// FW89 image destination",
     '''        if (req->cachedResource()->isImage())
            request.setHTTPAccept("image/*");''')

# Skip an idle JS tick without layout or painting. Use the same readiness
# test as eventDispatch, including its strict deadline check.
hook("platform/picasso/SharedTimerPS.cpp", "static bool timer_enable = false;",
     "// FW89 timer readiness",
     '''extern "C" bool ag_timer_due() {
    return timer_enable && currentTime() > timeout;
}''')

# Resolve lazy images when the element enters the document, including nodes
# parsed after blocking stylesheets and nodes created by page scripts.
hook("html/HTMLImageElement.cpp", "HTMLElement::insertedIntoDocument();",
     "// FW89 lazy image fallback",
     '''    String src = getAttribute(srcAttr).domString().stripWhiteSpace();
        if (!src.isEmpty() && !src.startsWith("data:"))
            return;
        String url = getAttribute("data-src").domString().stripWhiteSpace();
        if (url.isEmpty()) {
            url = getAttribute("srcset").domString().stripWhiteSpace();
            if (url.isEmpty())
                url = getAttribute("data-srcset").domString().stripWhiteSpace();
            unsigned end = 0;
            while (end < url.length() && url[end] > ' ' && url[end] != ',')
                end++;
            url = url.left(end);
        }
        if (!url.isEmpty() && !url.startsWith("data:")) {
            setAttribute(srcAttr, url);
        }''')

hook("../webview/ScrollViewMC.cpp",
     "context->clip(enclosingIntRect(visibleContentRect()));",
     'extern "C" bool ag_rows_restored(void);',
     '    if (!ag_rows_restored())')

hook("../webview/ScrollViewMC.cpp",
     "static_cast<const FrameView*>(this)->frame()->paint(context, documentDirtyRect);",
     'extern "C" void ag_restore_edge(void);',
     '    if (!parent()) ag_restore_edge();')


# Replace complete functions in the pinned sources, including on incremental builds.
def body(name, function, implementation, params=r"[^;{}]*?"):
    path = core / (name + ".cpp")
    old = path.read_text()
    pattern = r"(^[^\n{}]*?\b" + re.escape(function) + r"\(" + params + r"\)\s*(?:const\s*)?\{)[\s\S]*?^}"
    new, n = re.subn(pattern, lambda m: m[1] + "\n" + implementation + "\n}", old, flags=re.M)
    if n != 1:
        raise RuntimeError(f"{name} {function}: {n} definitions")
    if new != old:
        path.write_text(new)


# Keypad entry goes through fw89_editor_push and setValue(). Keep form controls,
# DOM ranges, markup and selection queries. Never advertise rich editing to JS.
for method in ("execCommand", "queryCommandEnabled", "queryCommandIndeterm",
               "queryCommandState", "queryCommandSupported", "inDesignMode"):
    body("dom/Document", "Document::" + method, "    return false;")
body("dom/Document", "Document::queryCommandValue", "    return String();")
body("dom/Document", "Document::setDesignMode", "")
body("page/Frame", "Frame::isContentEditable", "    return false;")
for method in ("isContentEditable", "isContentRichlyEditable"):
    body("html/HTMLElement", "HTMLElement::" + method, "    return false;")
body("html/HTMLElement", "HTMLElement::contentEditable", '    return "false";')
for method in ("canEditRichly", "execCommand", "insertTextWithoutSendingTextEvent",
               "insertLineBreak", "insertParagraphSeparator", "deleteWithDirection"):
    body("editing/Editor", "Editor::" + method, "    return false;")
for method in ("replaceSelectionWithFragment", "applyStyle", "applyParagraphStyle",
               "deleteRange", "indent", "outdent"):
    body("editing/Editor", "Editor::" + method, "")

# Drag/keyboard deletion and formatting would otherwise keep the entire
# composite edit command graph reachable through Editor's virtual methods.
body("page/Frame", "Frame::computeAndSetTypingStyle", "")
body("editing/Editor", "Editor::deleteSelectionWithSmartDelete", "", "bool smartDelete")

# Measure and paint from the same firmware glyph. Respect WebCore's positioning
# including word spacing, letter spacing and justification.
ps = "platform/picasso/"
body(ps + "FontDataPS", "FontData::platformInit", """    int metrics[4];
    ag_face(m_font.hfont(), metrics);
    m_ascent = metrics[0];
    m_lineSpacing = metrics[1];
    m_descent = m_lineSpacing - m_ascent;
    m_xHeight = metrics[2];
    m_spaceWidth = metrics[3];
    m_lineGap = 0;
    m_unitsPerEm = m_lineSpacing;""")
body(ps + "FontDataPS", "FontData::platformWidthForGlyph",
     "    return m_font.size() ? ag_advance(m_font.hfont(), glyph) : 0;")
body(ps + "FontPS", "Font::drawGlyphs", """    if (!font->m_font.size() || graphicsContext->paintingDisabled())
        return;
    Color color = graphicsContext->fillColor();
    if (!color.alpha())
        return;
    unsigned rgba = (unsigned(color.red()) << 24) | (color.green() << 16) |
                    (color.blue() << 8) | color.alpha();
    ps_context *gc = graphicsContext->platformContext();
    int style = ag_face(font->m_font.hfont(), nullptr);
    ps_point origin = { point.x(), point.y() };
    ps_world_to_viewport(gc, &origin);
    for (int i = from; i < from + numGlyphs; ++i) {
        ag_bitmap_text(gc, style, origin.x, origin.y, rgba, glyphBuffer.glyphAt(i));
        origin.x += glyphBuffer.advanceAt(i);
    }""")
for name in ("FontPS", "FontDataPS"):
    path = core / (ps + name + ".cpp")
    s = path.read_text()
    if 'extern "C" int ag_face' not in s:
        path.write_text(s.replace("namespace WebCore", '''extern "C" int ag_face(ps_font *, int *);
extern "C" int ag_advance(ps_font *, unsigned);
extern "C" void ag_bitmap_text(ps_context *, int, float, float, unsigned, unsigned);
namespace WebCore''', 1))

api = Path(sys.argv[1]) / "picasso/src/picasso_font_api.cpp"
if '#include "phone_font.h"' not in api.read_text():
    with api.open("a") as f:
        f.write('\n#include "phone_font.h"\n')

# Reserve a small box even when an image has no intrinsic dimensions yet.
# The normal imageChanged callback recalculates layout on completion.
for dimension, pixels in (("Width", 18), ("Height", 12)):
    hook("rendering/RenderImage.cpp", f"int RenderImage::calcReplaced{dimension}() const\n{{",
         f"// FW89 pending image {dimension}",
         f"    if (m_cachedImage && !m_cachedImage->isLoaded() && !m_cachedImage->errorOccurred() && !m_cachedImage->canRender(1)) return {pixels};")

hook("rendering/RenderImage.cpp", "    int topPad = paddingTop();",
     "// FW89 pending image indicator",
     """    if (m_cachedImage && !m_cachedImage->isLoaded() && !m_cachedImage->errorOccurred() && !m_cachedImage->canRender(1)) {
        int x = tx + leftBorder + leftPad, y = ty + topBorder + topPad;
        context->save();
        context->setStrokeStyle(SolidStroke);
        context->setStrokeColor(Color(0x78, 0x86, 0x96));
        context->setFillColor(Color(0xee, 0xf2, 0xf6));
        context->drawRect(IntRect(x, y, 18, 12));
        for (int i = 4; i <= 12; i += 4)
            context->fillRect(IntRect(x + i, y + 5, 2, 2), Color(0x38, 0x48, 0x58));
        context->restore();
        return;
    }""")

# Fitted pages have no horizontal navigation. A horizontal scrollbar would also
# become part of the document pixels reused by the vertical scroll cache.
hook("../webview/ScrollViewMC.cpp", "ScrollbarMode hScroll = m_data->m_hScrollbarMode;",
     'extern "C" bool ag_fit_width(void);',
     '    if (!parent() && ag_fit_width()) hScroll = ScrollbarAlwaysOff;')

# Common opaque backgrounds and link underlines don't need a vector path.
hook(ps + "GraphicsContextPS.cpp",
     "static inline void fillRectSourceOver(ps_context* gc, const FloatRect& rect, const Color& col)\n{",
     'extern "C" bool ag_solid(void *, float, float, float, float, unsigned);',
     """    if (col.alpha() == 255 && ag_solid(gc, rect.x(), rect.y(), rect.width(), rect.height(), col.rgb()))
        return;""")
hook(ps + "GraphicsContextPS.cpp", "    StrokeStyle savedStrokeStyle = strokeStyle();",
     "// FW89 fast underline",
     """    if (strokeThickness() <= 1 && strokeColor().alpha() == 255 &&
        ag_solid(m_data->context, point.x(), point.y(), width, 1, strokeColor().rgb()))
        return;""")

# A form's synchronous change handler can assign document.location.
# Route a top-level navigation through the same origin checks as a form GET.
hook("loader/FrameLoader.cpp",
     "void FrameLoader::scheduleLocationChange(const String& url, const String& referrer, bool lockHistory, bool wasUserGesture)\n{",
     'extern "C" bool page_location(const char*);',
     """    if (!m_frame->tree()->parent() && page_location(completeURL(url).url().utf8().data()))
        return;""")
