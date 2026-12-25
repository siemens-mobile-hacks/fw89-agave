// SPDX-License-Identifier: MIT
// Included in ImageSourcePS.cpp inside namespace WebCore.
extern "C" void page_image_close(void);
extern "C" const void *page_image(const char *, size_t, int *, int *);
class PhoneImage : public ImageDecoder {
	PixelsBuffer frame;

  public:
	void setData(const Vector<char> &data, bool complete) override {
		if (!complete || data.size() > 192 * 1024 || pixelPerBytes() != 2)
			return;
		int w, h;
		const void *pixels = page_image(data.data(), data.size(), &w, &h);
		if (!pixels) {
			setFailed();
			return;
		}
		frame.bytes().resize(w * h);
		memcpy(frame.bytes().data(), pixels, w * h * 2);
		page_image_close();
		frame.setRect(IntRect(0, 0, w, h));
		frame.ensureHeight(h);
		frame.setStatus(PixelsBuffer::FrameComplete);
		m_size = IntSize(w, h);
		m_sizeAvailable = true;
	}
	bool isSizeAvailable() override {
		return m_sizeAvailable;
	}
	PixelsBuffer *frameBufferAtIndex(size_t index) override {
		return !index && m_sizeAvailable ? &frame : nullptr;
	}
	bool supportsAlpha() const override {
		return false;
	}
};
