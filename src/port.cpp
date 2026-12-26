// SPDX-License-Identifier: MIT
// Agave platform glue. All WebCore callbacks, including these, run on the page worker.
#include "config.h"
#include "macross.h"
#include "WebView.h"
#include "WebEngine.h"
#include "Document.h"
#include "HTMLAnchorElement.h"
#include "HTMLNames.h"
#include "ResourceHandle.h"
#include "ResourceHandleManagerCurl.h"
#include "ResourceHandleInternalCurl.h"
#include "ResourceError.h"
#include "ResourceResponse.h"
#include "Frame.h"
#include "FrameView.h"
#include "global.h"

extern "C" int page_interrupt(void);
extern "C" int page_resource(const char *, const char **, const char **, bool);
extern "C" int page_queue_image(void *, const char *);
extern "C" int page_link(const char *, const char *, int, int, int, int, bool);
namespace WebCore {
// ResourceHandle::start takes one reference. Defer delivery until after the loader
// has recorded its new handle, even when a request is declined.
static ResourceHandleManager *manager;
static unsigned pending;
// A synchronous script request can consume the tokenizer's time slice.
// In that case its zero-delay continuation needs another system tick.
extern "C" bool ag_loading(MaCrossView *v) {
	Document *doc = v->view->mainframe()->document();
	return pending || (doc && doc->parsing());
}
ResourceHandleManager::ResourceHandleManager()
    : m_downloadTimer(this, &ResourceHandleManager::downloadTimerCallback), m_runningJobs(0) {
}
ResourceHandleManager *ResourceHandleManager::sharedInstance() {
	if (!manager)
		manager = new ResourceHandleManager;
	return manager;
}
void ResourceHandleManager::releaseAllResourceJobs() {
}
void ResourceHandleManager::add(ResourceHandle *h) {
	++pending;
	m_resourceHandleList.append(h);
	if (!m_downloadTimer.isActive())
		m_downloadTimer.startOneShot(0);
}
void ResourceHandleManager::cancel(ResourceHandle *h) {
	h->getInternal()->m_cancelled = true;
}
static void decline(ResourceHandle *h) {
	if (h->client())
		h->client()->didFail(h, ResourceError("Agave", 1, h->request().url().url(), "Unavailable"));
}
void ResourceHandleManager::startSyncJob(ResourceHandle *h) {
	decline(h);
}
extern "C" void ag_image_done(void *handle, const char *bytes, const char *mime, int n) {
	ResourceHandle *h = static_cast<ResourceHandle *>(handle);
	const KURL &url = h->request().url();
	if (!h->getInternal()->m_cancelled && h->client()) {
		if (n < 0)
			decline(h);
		else {
			ResourceResponse response(url, mime, n, "utf-8", "");
			response.setHTTPStatusCode(200);
			h->client()->didReceiveResponse(h, response);
			if (h->client() && !h->getInternal()->m_cancelled)
				h->client()->didReceiveData(h, bytes, n, n);
			if (h->client() && !h->getInternal()->m_cancelled)
				h->client()->didFinishLoading(h);
		}
	}
	h->deref();
}

void ResourceHandleManager::downloadTimerCallback(Timer<ResourceHandleManager> *) {
	if (m_resourceHandleList.isEmpty())
		return;
	ResourceHandle *h = m_resourceHandleList[0];
	m_resourceHandleList.remove(0);
	--pending;
	const char *bytes = nullptr, *mime = nullptr;
	bool queued = false;
	int n = -1;
	if (!h->getInternal()->m_cancelled && h->client() && h->request().httpMethod() == "GET") {
		CString url = h->request().url().url().utf8();
		if (h->request().httpAccept() == "image/*")
			queued = page_queue_image(h, url.data()) == 0;
		else
			n = page_resource(
			        url.data(), &bytes, &mime, h->request().httpAccept().startsWith("text/css"));
	}
	if (!queued)
		ag_image_done(h, bytes, mime, n);
	if (!m_resourceHandleList.isEmpty() && !m_downloadTimer.isActive())
		m_downloadTimer.startOneShot(0);
}
} // namespace WebCore
using namespace WebCore;
extern "C" void ag_style(MaCrossView *v, const char *css) {
	v->view->mainframe()->setUserStyleSheet(String::fromUTF8(css));
}
#if ENABLE(QJS)
static int interrupted(JSRuntime *, void *) {
	return page_interrupt();
}
extern "C" void ag_limit() {
	JS_SetInterruptHandler(GLOBAL()->runtime, interrupted, nullptr);
	JS_SetMaxStackSize(GLOBAL()->runtime, 56 * 1024);
	JS_SetMemoryLimit(GLOBAL()->runtime, 1024 * 1024);
}
#else
extern "C" void ag_limit() {
}
#endif
#include "RenderImage.h"
#include "CachedImage.h"
#include "RenderInline.h"
#include "InlineFlowBox.h"
#include "HTMLInputElement.h"
#include "HTMLSelectElement.h"
#include "HTMLOptionElement.h"
#include "HTMLTextAreaElement.h"
#include "HTMLFormElement.h"
#include "HTMLButtonElement.h"

extern "C" int page_control(const char *, const char *, int, int, int, int, int);
extern "C" bool page_choice(int, unsigned, const char *, bool);
static HTMLGenericFormElement *controls[192];

static Element *linked_image(Node *a) {
	for (Node *n = a->firstChild(); n; n = n->traverseNextNode(a))
		if (n->hasTagName(HTMLNames::imgTag))
			return static_cast<Element *>(n);
	return nullptr;
}

static String image_label(Element *img) {
	String label = img->getAttribute(HTMLNames::altAttr).domString().stripWhiteSpace();
	return label.isEmpty() ? String("[Image]") : label;
}

// An empty replaced element can't wrap its alt text. Give image-only links
// a real text run in the fitted rendering copy when the bitmap is unavailable.
extern "C" void ag_image_links(MaCrossView *v) {
	Document *doc = v->view->mainframe()->document();
	if (!doc)
		return;
	for (Node *n = doc->firstChild(); n; n = n->traverseNextNode(doc)) {
		if (!n->isLink() || !n->hasTagName(HTMLNames::aTag))
			continue;
		Element *img = linked_image(n);
		if (!img || !n->textContent().stripWhiteSpace().isEmpty())
			continue;
		if (img->renderer() && img->renderer()->isImage()) {
			auto cached = static_cast<RenderImage *>(img->renderer())->cachedImage();
			if (cached && (!cached->isLoaded() || cached->canRender(1)))
				continue;
		}
		ExceptionCode ec = 0;
		n->setTextContent(image_label(img), ec);
	}
}
extern "C" void page_fragment(int, int, int, int);
static void anchor(HTMLAnchorElement *a) {
	String label = a->textContent().stripWhiteSpace();
	IntRect r = a->getRect();
	auto renderer = a->renderer();
	if (label.isEmpty()) {
		if (auto img = linked_image(a)) {
			label = image_label(img);
			if (img->renderer()) {
				r = img->renderer()->absoluteBoundingBoxRect();
				renderer = img->renderer();
			}
		}
	}
	InlineRunBox *line = nullptr;
	int x = 0, y = 0;
	if (renderer->isRenderInline() && renderer->absolutePosition(x, y)) {
		line = static_cast<RenderInline *>(renderer)->firstLineBox();
		if (line)
			r = IntRect(x + line->xPos(), y + line->yPos(), line->width(), line->height());
	}
	if (!page_link(a->href().utf8().data(), label.utf8().data(), r.x(), r.y(), r.width(),
	            r.height(), renderer->isImage()))
		return;
	if (line)
		for (line = line->nextLineBox(); line; line = line->nextLineBox())
			page_fragment(x + line->xPos(), y + line->yPos(), line->width(), line->height());
}

static void collect(Document *doc, Node *start, Node *end);
extern "C" int ag_links(MaCrossView *v, int screen) {
	Document *doc = v->view->mainframe()->document();
	if (!doc)
		return 0;
	for (auto &c : controls) {
		if (c)
			c->deref();
		c = nullptr;
	}
	// Long navigation menus can consume the entire bounded link table.
	// Start at the visible main landmark and wrap to the header last.
	if (screen > 0) {
		for (Node *n = doc->firstChild(); n; n = n->traverseNextNode(doc)) {
			if (!n->renderer() || !n->isElementNode())
				continue;
			auto e = static_cast<Element *>(n);
			if (e->localName() != "main" && e->getAttribute(String("role")) != "main")
				continue;
			IntRect r = e->getRect();
			if (r.y() >= screen && r.height() > 0) {
				collect(doc, n, nullptr);
				collect(doc, doc->firstChild(), n);
				return r.y();
			}
		}
	}
	collect(doc, doc->firstChild(), nullptr);
	return 0;
}
static void collect(Document *doc, Node *start, Node *end) {
	for (Node *n = start; n && n != end; n = n->traverseNextNode(doc)) {
		if (!n->renderer())
			continue;
		if (n->isLink() && n->hasTagName(HTMLNames::aTag)) {
			anchor(static_cast<HTMLAnchorElement *>(n));
			continue;
		}
		String label, value;
		int kind = 1;
		if (n->hasTagName(HTMLNames::inputTag)) {
			auto field = static_cast<HTMLInputElement *>(n);
			if (field->type() == "hidden" || field->type() == "file")
				continue;
			if (field->isTextField()) {
				kind = field->type() == "password" ? 3 : 2;
				if (kind == 2)
					value = field->value();
				label = field->name();
				if (label.isEmpty())
					label = field->type();
			} else if (field->type() == "checkbox" || field->type() == "radio") {
				label = String(field->checked() ? "[x] " : "[ ] ") + field->name();
			} else if (field->isTextButton())
				label = field->value();
			else
				label = field->name();
		} else if (n->hasTagName(HTMLNames::textareaTag)) {
			auto field = static_cast<HTMLTextAreaElement *>(n);
			kind = 2;
			value = field->value();
			label = field->name();
		} else if (n->hasTagName(HTMLNames::selectTag)) {
			auto select = static_cast<HTMLSelectElement *>(n);
			kind = 4;
			label = select->name();
			int selected = select->selectedIndex();
			if (selected >= 0) {
				auto option = static_cast<HTMLOptionElement *>(select->item(selected));
				if (option)
					label = option->text();
			}
			if (label.isEmpty())
				label = "Select";
		} else if (n->hasTagName(HTMLNames::buttonTag))
			label = n->textContent();
		else
			continue;
		auto c = static_cast<HTMLGenericFormElement *>(n);
		if (c->disabled() || (kind > 1 && c->isReadOnlyControl()))
			continue;
		if (label.isEmpty())
			label = kind == 1 ? "Button" : "Edit";
		IntRect r = c->getRect();
		int index = page_control(label.utf8().data(), value.utf8().data(), kind, r.x(), r.y(),
		        r.width(), r.height());
		if (index >= 0) {
			if (kind == 4) {
				auto select = static_cast<HTMLSelectElement *>(c);
				const auto &items = select->listItems();
				unsigned optionIndex = 0;
				for (unsigned j = 0; j < items.size(); ++j) {
					if (!items[j]->hasTagName(HTMLNames::optionTag))
						continue;
					auto option = static_cast<HTMLOptionElement *>(items[j]);
					if (!option->disabled() && !page_choice(index, optionIndex,
					            option->text().utf8().data(), option->selected()))
						break;
					++optionIndex;
				}
			}
			controls[index] = c;
			c->ref();
		}
	}
}
extern "C" void ag_activate(int index, const char *text, bool submit, int choice) {
	auto c = controls[index];
	if (!c || !c->inDocument() || c->disabled())
		return;
	if (submit) {
		if (c->form())
			c->form()->submitClick(nullptr);
		return;
	}
	if (text) {
		String value = String::fromUTF8(text);
		if (c->hasTagName(HTMLNames::inputTag))
			static_cast<HTMLInputElement *>(c)->setValue(value);
		else if (c->hasTagName(HTMLNames::textareaTag))
			static_cast<HTMLTextAreaElement *>(c)->setValue(value);
		c->onChange();
	} else if (c->hasTagName(HTMLNames::selectTag)) {
		auto s = static_cast<HTMLSelectElement *>(c);
		if (choice < 0 || unsigned(choice) >= s->length())
			return;
		auto option = static_cast<HTMLOptionElement *>(s->item(choice));
		if (!option || option->disabled())
			return;
		if (s->multiple()) {
			option->setSelectedState(!option->selected());
			s->onChange();
		} else if (choice != s->selectedIndex()) {
			s->setSelectedIndex(choice, true, false);
			s->onChange();
		}
	} else
		c->click();
}
#if ENABLE(QJS)
extern "C" const char *page_storage_read();
extern "C" int page_storage_write(const char *);
static JSValue store(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
	if (argc != 1)
		return JS_FALSE;
	const char *json = JS_ToCString(ctx, argv[0]);
	if (!json)
		return JS_EXCEPTION;
	int ret = page_storage_write(json);
	JS_FreeCString(ctx, json);
	return JS_NewBool(ctx, ret == 0);
}
extern "C" int page_fetch(const char *, const char **, int *);
static JSValue fetch_text(JSContext *ctx, JSValueConst, int argc, JSValueConst *argv) {
	if (argc != 1)
		return JS_NULL;
	const char *url = JS_ToCString(ctx, argv[0]);
	if (!url)
		return JS_EXCEPTION;
	const char *bytes = nullptr;
	int status = 0;
	int length = page_fetch(url, &bytes, &status);
	JS_FreeCString(ctx, url);
	if (length < 0)
		return JS_NULL;
	JSValue pair = JS_NewArray(ctx);
	JS_SetPropertyUint32(ctx, pair, 0, JS_NewInt32(ctx, status));
	JS_SetPropertyUint32(ctx, pair, 1, JS_NewStringLen(ctx, bytes, length));
	return pair;
}
extern "C" void ag_storage(void *context) {
	auto ctx = static_cast<JSContext *>(context);
	const char *saved = page_storage_read();

	// Pass data as a string argument. Never evaluate bytes read from flash.
	static const char api[] = R"JS((function(saved,write,read){
   globalThis.fetch=async function(url,options={}){
     if(options.body || (options.method||"GET").toUpperCase()!=="GET" ||
        options.headers || options.credentials==="omit") throw new TypeError("Unsupported request");
     const response=read(String(url));
     if(!response)throw new TypeError("Request unavailable");
     const [status,body]=response;
     return {status,ok:status>=200&&status<300,text:async()=>body,json:async()=>JSON.parse(body)};
   };
   if(saved===null)return;
   const stringify=JSON.stringify, keys=Object.keys;
   const data=Object.assign(Object.create(null), JSON.parse(saved));
   function commit(next){
     if(!write(stringify(next)))throw new Error("Storage quota exceeded");
     for(const k of keys(data))delete data[k];
     Object.assign(data,next);
   }
   Object.defineProperty(globalThis,"localStorage",{value:{
     get length(){return keys(data).length},
     key(i){return keys(data)[i]??null},
     getItem(k){return data[String(k)]??null},
     setItem(k,v){commit({...data,[String(k)]:String(v)})},
     removeItem(k){let next={...data};delete next[k];commit(next)},
     clear(){commit({})}
   }});
 }))JS";
	JSValue fn = JS_Eval(ctx, api, sizeof(api) - 1, "storage", JS_EVAL_TYPE_GLOBAL);
	JSValue args[] = {saved ? JS_NewString(ctx, saved) : JS_NULL,
	        JS_NewCFunction(ctx, store, "write", 1), JS_NewCFunction(ctx, fetch_text, "read", 1)};
	JSValue result = JS_Call(ctx, fn, JS_UNDEFINED, 3, args);
	if (JS_IsException(result))
		JS_FreeValue(ctx, JS_GetException(ctx));
	JS_FreeValue(ctx, result);
	JS_FreeValue(ctx, fn);
	JS_FreeValue(ctx, args[0]);
	JS_FreeValue(ctx, args[1]);
	JS_FreeValue(ctx, args[2]);
}
#endif
