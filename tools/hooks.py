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
