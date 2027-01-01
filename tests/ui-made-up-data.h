#ifndef KYTYLINK_TESTS_UI_MADE_UP_DATA_H_
#define KYTYLINK_TESTS_UI_MADE_UP_DATA_H_

#include "app/ui/data.h"

#include <string>
#include <vector>

// A box that is not there. It notes what the pages ask for and does it at the next Go().
class MadeUpData: public KytyLink::AppData {
public:
	static constexpr const char* CODE = "482915";

	MadeUpData() {
		state.report  = "Android/data/kytylink.app/files/report.txt";
		state.version = KYTYLINK_VERSION;
	}

	KytyLink::AppState       state;
	std::vector<std::string> wishes;             // all that was asked for
	bool                     pictures   = true;  // there are any
	int                      picture_ms = 0;     // that each takes to arrive
	int                      icon       = 512;   // their width
	int                      icon_height = 0;    // 0: square, as a title's own are
	// Of the titles' backgrounds; 0: none has one. The first is bright, the second dark, the third busy, the fourth has none, and so on.
	// A picture for the start have the first two: each the other one's background.
	int                      background = 1920;
	int                      background_ms = 0;
	bool                     start         = true;  // false: nobody has one
	enum class Layer : uint8_t { Own, None, Whole } layer = Layer::Own; // over it: the title's logo or nothing, no layer at all, a picture without anything clear
	std::vector<std::string> asked_for;          // of all that but the icons, "<title> background 1280"
	uint64_t                 now_us     = 0;
	bool                     follows    = true;  // it does what is asked; false: it only notes it

	void Boxes();                 // one of each kind, the new one between the paired ones
	void Connected(size_t titles); // to the paired one
	void Run(KytyLink::TitleStep step);
	void Go(); // a step on: connecting is connected, starting is loading, loading runs, closing is closed

	const KytyLink::AppState& State() override { return state; }
	bool Picture(const std::string& title, KytyLink::Art kind, int width, int height, KytyLink::TitlePicture& picture) override;
	bool Lacks(const std::string& title, KytyLink::Art kind, int width, int height) override;
	void FindAt(const std::string& address) override;
	void AskForCode(const std::string& box) override;
	void SendCode(const std::string& code) override;
	void StopPairing() override;
	void Connect(const std::string& box) override;
	void TryAgain(const std::string& box) override;
	void Disconnect() override;
	void Unpair(const std::string& box) override;
	void DismissProblem() override;
	void Start(const std::string& title, bool in_vr, const std::string& running) override;
	void Continue() override;
	void Play(int player) override;
	void ShowPages() override;
	void CloseTitle(const std::string& running) override;
	void WaitLonger() override;
	void EndTitle(const std::string& running) override;
	void Set(const KytyLink::Settings& settings) override;
	void MakeReport() override { wishes.emplace_back("report"); }
	void AddToSteam() override { wishes.emplace_back("steam"); }
	void Update() override { wishes.emplace_back("update"); }
	void Quit() override;

private:
	KytyLink::SystemInfo* Box(const std::string& id);
	[[nodiscard]] int     Kind(const std::string& title) const;

	struct Asked {
		std::string   title;
		KytyLink::Art kind;
		uint64_t      at_us;
	};
	std::vector<Asked> m_asked;
	std::string        m_pairs_with;
	std::string        m_code;
};

#endif // KYTYLINK_TESTS_UI_MADE_UP_DATA_H_
