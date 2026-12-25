# SPDX-License-Identifier: MIT
"""Route user-initiated WebCore submissions and top-frame storage to FW89."""
from pathlib import Path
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
