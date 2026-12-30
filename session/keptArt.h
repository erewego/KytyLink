#ifndef KYTYLINK_SESSION_KEPTART_H_
#define KYTYLINK_SESSION_KEPTART_H_

#include "app/ui/data.h"
#include "protocol/library.h"
#include "transport/keys.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace KytyLink {

// One picture of a title, in one size, as it was at one time.
struct ArtName {
	TitleId  title = {};
	ArtKind  kind  = ArtKind::Icon;
	ArtSize  size  = ArtSize::Small;
	uint64_t stamp = 0; // TitleFacts::art

	bool operator==(const ArtName&) const = default;
};

// The largest that it may be, both ways.
PictureSize MostOf(ArtKind kind, ArtSize size);
// What the page has to be given for a place of this size.
ArtSize     SizeFor(ArtKind kind, int width, int height);

// "<title>-<kind>-<size>-<stamp>", and .png or .jpg behind it. Of all that is in it only the id is the host's own word, and that is letters, digits, - and _.
std::string            FileOf(const ArtName& name, ArtCoding coding = ArtCoding::Png);
std::optional<ArtName> NameOf(const std::string& file); // nothing: it is none of these

// Unpacks a PNG or a JPEG, whichever its bytes are. It has to have the size that was said, if one was, and no more than `most`: that is looked at before anything is unpacked. False: it is of no use.
bool UnpackArt(std::span<const uint8_t> bytes, PictureSize most, std::optional<PictureSize> said, TitlePicture& picture);

// The pictures that the app keeps of the systems, so that each comes over the network once: `folder`/<mark of the system's lasting key>/FileOf. Beyond `most` bytes in all, those go first that
// were not looked at for longest. One thread; the disk is slow.
class KeptArt {
public:
	static constexpr uint64_t MOST = uint64_t {256} << 20u;

	explicit KeptArt(uint64_t most = MOST): m_most(most) {}

	// The system's own folder in `folder`.
	static std::filesystem::path FolderOf(const std::filesystem::path& folder, const PublicKey& system);

	// `of`: FolderOf. False: it is not there, or cannot be read.
	bool Read(const std::filesystem::path& of, const ArtName& name, std::vector<uint8_t>& bytes) const;
	// In place of all others of the same title, kind and size.
	void Store(const std::filesystem::path& of, const ArtName& name, std::span<const uint8_t> bytes);
	void Remove(const std::filesystem::path& of, const ArtName& name);
	void Forget(const std::filesystem::path& of); // all of a system's

private:
	void MakeRoom(const std::filesystem::path& folder);

	const uint64_t        m_most;
	std::filesystem::path m_counted;   // the folder that
	uint64_t              m_bytes = 0; // are in
};

} // namespace KytyLink

#endif // KYTYLINK_SESSION_KEPTART_H_
