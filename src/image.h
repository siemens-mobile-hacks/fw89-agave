// SPDX-License-Identifier: MIT
// Included in ImageSourcePS.cpp inside namespace WebCore.
extern "C" size_t page_image_pixels(void);
extern "C" bool page_image(const char *, size_t, unsigned char *, int *, int *);
class PhoneImage : public ImageDecoder {
	PixelsBuffer frame;

  public:
	void setData(const Vector<char> &data, bool complete) override {
		if (!complete || data.size() > 192 * 1024 || pixelPerBytes() != 2)
			return;
		// Allocate before opening a firmware handle. A page-limit abort must
		// never leave the SDK decoder or its temporary storage outstanding.
		frame.bytes().resize(page_image_pixels());
		int w, h;
		if (!page_image(data.data(), data.size(), frame.bytes().data(), &w, &h)) {
			setFailed();
			return;
		}
		frame.bytes().resize(w * h);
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
