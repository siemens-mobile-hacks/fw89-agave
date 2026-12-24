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
extern "C" int page_resource(const char *, const char **, const char **);
extern "C" void page_link(const char *, const char *, int, int, int, int);
namespace WebCore {
// ResourceHandle::start takes one reference. Defer delivery until after the loader
// has recorded its new handle, even when a request is declined.
static ResourceHandleManager *manager;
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
void ResourceHandleManager::downloadTimerCallback(Timer<ResourceHandleManager> *) {
	if (m_resourceHandleList.isEmpty())
		return;
	ResourceHandle *h = m_resourceHandleList[0];
	m_resourceHandleList.remove(0);
	const KURL &url = h->request().url();
	const char *bytes = nullptr, *mime = nullptr;
	if (!h->getInternal()->m_cancelled && h->client()) {
		int n = h->request().httpMethod() == "GET"
		                ? page_resource(url.url().utf8().data(), &bytes, &mime)
		                : -1;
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
extern "C" void ag_links(MaCrossView *v) {
	Document *doc = v->view->mainframe()->document();
	if (!doc)
		return;
	for (Node *n = doc->firstChild(); n; n = n->traverseNextNode(doc)) {
		if (!n->isLink() || !n->hasTagName(HTMLNames::aTag) || !n->renderer())
			continue;
		HTMLAnchorElement *a = static_cast<HTMLAnchorElement *>(n);
		IntRect r = a->getRect();
		page_link(a->href().utf8().data(), a->textContent().utf8().data(), r.x(), r.y(), r.width(),
		        r.height());
	}
}
