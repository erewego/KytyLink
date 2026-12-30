#include "app/headset/handModels.h"

#include "app/headset/glbReader.h"
#include "app/headset/handControls.h"
#include "transport/sleeper.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace KytyLink {

namespace {

constexpr uint64_t AGAIN_US      = 1000000; // what was not there is asked for again after so long,
constexpr uint64_t MOST_AGAIN_US = 64000000; // and after twice as long each time
constexpr uint32_t MOST_LISTED   = 8;        // models that a headset has for its controllers at a time
constexpr uint32_t MOST_NODES    = MOST_MODEL_JOINTS - 1;
constexpr float    MOST_MOVED_M  = MOST_MODEL_M;

constexpr std::array<const char*, 2> NAMES = {"left", "right"};
constexpr std::array<const char*, 2> USERS = {"/user/hand/left", "/user/hand/right"};
constexpr std::array<const char*, 2> FILES = {"/model_fb/controller/left", "/model_fb/controller/right"};

} // namespace

void HandModels::Begin(const Runtime& runtime, XrSession session, Wish wish) {
	End();
	m_runtime = &runtime;
	m_session = session;
	m_way     = wish == Wish::Own ? runtime.GivesModels() : Runtime::Models::None;
	m_none    = wish != Wish::Own ? "that is wanted" : m_way == Runtime::Models::None ? runtime.WhyNoModels() : "";
	const auto& xr = runtime.Calls();
	for (size_t i = 0; i < 2; i++) {
		const bool found = XR_SUCCEEDED(xr.StringToPath(runtime.Instance(), USERS[i], &m_paths[i])) &&
		                   (m_way != Runtime::Models::Whole || XR_SUCCEEDED(xr.StringToPath(runtime.Instance(), FILES[i], &m_files[i])));
		if (!found && m_way != Runtime::Models::None) {
			m_way  = Runtime::Models::None;
			m_none = "the headset's software does not know the names of the hands";
		}
	}
	if (m_way == Runtime::Models::Whole) {
		m_entries.resize(2);
		for (size_t i = 0; i < 2; i++) {
			m_entries[i].id   = i;
			m_entries[i].hand = static_cast<int>(i);
		}
	}
}

void HandModels::End() {
	{
		const std::scoped_lock lock(m_lock);
		m_stop = true;
		m_jobs.clear();
	}
	m_thread.Join();
	for (auto& done: m_done) {
		if (done.handle != XR_NULL_HANDLE) {
			m_runtime->Calls().DestroyRenderModelEXT(done.handle);
		}
	}
	for (auto& entry: m_entries) {
		Drop(entry);
	}
	m_done.clear();
	m_entries.clear();
	m_known.clear();
	m_file.Release();
	m_placed.clear();
	m_plain.reset();
	m_list_why.clear();
	m_said    = {};
	m_count   = 0;
	m_since   = {};
	m_hands   = {};
	m_list_at = 0;
	m_others  = true;
	m_stop = m_works = false;
	m_way     = Runtime::Models::None;
	m_session = XR_NULL_HANDLE;
	m_runtime = nullptr;
}

// ---- The thread's

std::string HandModels::Failed(const char* call, XrResult result) const {
	return std::string(call) + ": " + m_runtime->Calls().Name(m_runtime->Instance(), result);
}

void HandModels::Run() {
	while (true) {
		Job job;
		{
			const std::scoped_lock lock(m_lock);
			if (m_stop || m_jobs.empty()) {
				m_works = false;
				return;
			}
			job = m_jobs.front();
			m_jobs.pop_front();
		}
		Done           done {.id = job.id};
		const uint64_t from = NowUs();
		m_way == Runtime::Models::Moving ? LoadMoving(job, done) : LoadWhole(job, done);
		m_file.Release(); // (a few megabytes that are hardly ever needed again)
		done.took_ms = static_cast<uint32_t>((NowUs() - from) / 1000);
		const std::scoped_lock lock(m_lock);
		m_done.push_back(std::move(done));
	}
}

bool HandModels::Known(Done& done) {
	const auto at = std::ranges::find(m_known, done.key, &std::pair<Key, std::shared_ptr<const HandModel>>::first);
	if (at == m_known.end()) {
		return false;
	}
	done.model = at->second;
	std::rotate(at, at + 1, m_known.end());
	return true;
}

void HandModels::Understand(size_t bytes, std::span<const std::string> names, Done& done) {
	auto        model = std::make_shared<HandModel>();
	std::string why;
	if (!ReadGlb({m_file.Data(), bytes}, names, *model, why)) {
		done.why = "its model cannot be shown: " + why;
		return;
	}
	done.model = std::move(model);
	if (m_known.size() >= MOST_MODELS) {
		m_known.erase(m_known.begin());
	}
	m_known.emplace_back(done.key, done.model);
}

void HandModels::LoadMoving(const Job& job, Done& done) {
	const auto&                      xr = m_runtime->Calls();
	const XrRenderModelCreateInfoEXT create {XR_TYPE_RENDER_MODEL_CREATE_INFO_EXT, nullptr, job.id, static_cast<uint32_t>(KNOWN_GLTF.size()), KNOWN_GLTF.data()};
	XrResult                         r = xr.CreateRenderModelEXT(m_session, &create, &done.handle);
	if (XR_FAILED(r)) {
		done.handle = XR_NULL_HANDLE;
		done.why    = Failed("xrCreateRenderModelEXT", r);
		return;
	}
	const XrRenderModelPropertiesGetInfoEXT about {XR_TYPE_RENDER_MODEL_PROPERTIES_GET_INFO_EXT};
	XrRenderModelPropertiesEXT              properties {XR_TYPE_RENDER_MODEL_PROPERTIES_EXT};
	if (XR_FAILED(r = xr.GetRenderModelPropertiesEXT(done.handle, &about, &properties))) {
		done.why = Failed("xrGetRenderModelPropertiesEXT", r);
	} else {
		std::ranges::copy(properties.cacheId.data, done.key.begin());
		done.nodes = properties.animatableNodeCount <= MOST_NODES ? properties.animatableNodeCount : 0; // (one with more of them rests)
		if (!Known(done)) {
			const XrRenderModelAssetCreateInfoEXT which {XR_TYPE_RENDER_MODEL_ASSET_CREATE_INFO_EXT, nullptr, properties.cacheId};
			XrRenderModelAssetEXT                 asset = XR_NULL_HANDLE;
			std::vector<std::string>              names;
			if (XR_FAILED(r = xr.CreateRenderModelAssetEXT(m_session, &which, &asset))) {
				done.why   = Failed("xrCreateRenderModelAssetEXT", r);
				done.later = r == XR_ERROR_RENDER_MODEL_ASSET_UNAVAILABLE_EXT;
			} else {
				uint32_t   bytes = 0;
				const bool is    = Fetch(asset, names, done.nodes, done);
				bytes            = static_cast<uint32_t>(m_file.Count());
				xr.DestroyRenderModelAssetEXT(asset);
				is ? Understand(bytes, names, done) : void();
			}
		}
	}
	if (done.model == nullptr) {
		xr.DestroyRenderModelEXT(std::exchange(done.handle, XR_NULL_HANDLE));
	}
}

bool HandModels::Fetch(XrRenderModelAssetEXT asset, std::vector<std::string>& names, uint32_t nodes, Done& done) {
	const auto&                            xr = m_runtime->Calls();
	const XrRenderModelAssetDataGetInfoEXT about {XR_TYPE_RENDER_MODEL_ASSET_DATA_GET_INFO_EXT};
	XrRenderModelAssetDataEXT              data {XR_TYPE_RENDER_MODEL_ASSET_DATA_EXT};
	XrResult                               r = xr.GetRenderModelAssetDataEXT(asset, &about, &data);
	if (XR_FAILED(r)) {
		done.why = Failed("xrGetRenderModelAssetDataEXT", r);
		return false;
	}
	const uint32_t bytes = data.bufferCountOutput;
	if (bytes == 0 || bytes > MOST_MODEL_BYTES || !m_file.AtLeast(bytes)) {
		done.why = "its model has " + std::to_string(bytes) + " bytes";
		return false;
	}
	data.bufferCapacityInput = bytes;
	data.buffer              = m_file.Data();
	if (XR_FAILED(r = xr.GetRenderModelAssetDataEXT(asset, &about, &data)) || data.bufferCountOutput != bytes) {
		done.why = Failed("xrGetRenderModelAssetDataEXT", r);
		return false;
	}
	std::vector<XrRenderModelAssetNodePropertiesEXT> parts(nodes);
	const XrRenderModelAssetPropertiesGetInfoEXT     which {XR_TYPE_RENDER_MODEL_ASSET_PROPERTIES_GET_INFO_EXT};
	XrRenderModelAssetPropertiesEXT                  properties {XR_TYPE_RENDER_MODEL_ASSET_PROPERTIES_EXT, nullptr, nodes, parts.data()};
	if (nodes != 0 && XR_SUCCEEDED(xr.GetRenderModelAssetPropertiesEXT(asset, &which, &properties))) { // (without their names nothing moves, and that is all)
		for (const auto& part: parts) {
			names.emplace_back(part.uniqueName, std::find(std::begin(part.uniqueName), std::end(part.uniqueName), '\0'));
		}
	}
	return true;
}

void HandModels::LoadWhole(const Job& job, Done& done) {
	const auto& xr    = m_runtime->Calls();
	uint32_t    count = 0;
	XrResult    r     = xr.EnumerateRenderModelPathsFB(m_session, 0, &count, nullptr); // (nothing is to be had before it was asked)
	if (XR_FAILED(r)) {
		done.why = Failed("xrEnumerateRenderModelPathsFB", r);
		return;
	}
	XrRenderModelCapabilitiesRequestFB can {XR_TYPE_RENDER_MODEL_CAPABILITIES_REQUEST_FB, nullptr, XR_RENDER_MODEL_SUPPORTS_GLTF_2_0_SUBSET_1_BIT_FB | XR_RENDER_MODEL_SUPPORTS_GLTF_2_0_SUBSET_2_BIT_FB};
	XrRenderModelPropertiesFB          properties {XR_TYPE_RENDER_MODEL_PROPERTIES_FB, &can};
	const std::string                  none = "the headset has no model of it now";
	r = xr.GetRenderModelPropertiesFB(m_session, job.path, &properties);
	if (XR_FAILED(r)) {
		done.why = Failed("xrGetRenderModelPropertiesFB", r);
		return;
	}
	if (r == XR_RENDER_MODEL_UNAVAILABLE_FB || properties.modelKey == XR_NULL_RENDER_MODEL_KEY_FB) {
		done.why   = none;
		done.later = true;
		return;
	}
	static_assert(sizeof(properties.modelKey) <= sizeof(Key));
	std::memcpy(done.key.data(), &properties.modelKey, sizeof(properties.modelKey));
	if (Known(done)) {
		return;
	}
	const XrRenderModelLoadInfoFB which {XR_TYPE_RENDER_MODEL_LOAD_INFO_FB, nullptr, properties.modelKey};
	XrRenderModelBufferFB         data {XR_TYPE_RENDER_MODEL_BUFFER_FB};
	r = xr.LoadRenderModelFB(m_session, &which, &data);
	const uint32_t bytes = data.bufferCountOutput;
	if (XR_SUCCEEDED(r) && r != XR_RENDER_MODEL_UNAVAILABLE_FB && bytes != 0) {
		if (bytes > MOST_MODEL_BYTES || !m_file.AtLeast(bytes)) {
			done.why = "its model has " + std::to_string(bytes) + " bytes";
			return;
		}
		data.bufferCapacityInput = bytes;
		data.buffer              = m_file.Data();
		r                        = xr.LoadRenderModelFB(m_session, &which, &data);
	}
	if (XR_FAILED(r)) {
		done.why = Failed("xrLoadRenderModelFB", r);
	} else if (r == XR_RENDER_MODEL_UNAVAILABLE_FB || bytes == 0 || data.bufferCountOutput != bytes) {
		done.why   = none;
		done.later = true;
	} else {
		Understand(bytes, {}, done);
	}
}

// ---- The drawing thread's

void HandModels::Load(Entry& entry) {
	entry.pending  = true;
	entry.again_at = 0;
	bool begins    = false;
	{
		const std::scoped_lock lock(m_lock);
		m_jobs.push_back({entry.id, m_way == Runtime::Models::Whole ? m_files[entry.id] : XR_NULL_PATH});
		begins = !std::exchange(m_works, true);
	}
	if (!begins) {
		return;
	}
	m_thread.Join(); // (the last one has nothing more to do)
	if (!m_thread.Start<&HandModels::Run>(*this, "hand-models")) {
		const std::scoped_lock lock(m_lock);
		m_works = false;
		for (const auto& job: std::exchange(m_jobs, {})) {
			m_done.push_back({.id = job.id, .why = "the system gives no thread to read its model", .later = true});
		}
	}
}

void HandModels::Drop(Entry& entry) {
	const auto& xr = m_runtime->Calls();
	if (entry.space != XR_NULL_HANDLE) {
		xr.DestroySpace(std::exchange(entry.space, XR_NULL_HANDLE));
	}
	if (entry.handle != XR_NULL_HANDLE) {
		xr.DestroyRenderModelEXT(std::exchange(entry.handle, XR_NULL_HANDLE));
	}
}

void HandModels::FindHand(Entry& entry) const {
	const XrInteractionRenderModelTopLevelUserPathGetInfoEXT of {XR_TYPE_INTERACTION_RENDER_MODEL_TOP_LEVEL_USER_PATH_GET_INFO_EXT, nullptr, static_cast<uint32_t>(m_paths.size()), m_paths.data()};
	XrPath                                                   path = XR_NULL_PATH;
	const bool                                               said = XR_SUCCEEDED(m_runtime->Calls().GetRenderModelPoseTopLevelUserPathEXT(entry.handle, &of, &path)) && path != XR_NULL_PATH;
	entry.hand                                                    = said && path == m_paths[LEFT] ? static_cast<int>(LEFT) : said && path == m_paths[RIGHT] ? static_cast<int>(RIGHT) : -1;
}

void HandModels::TakeDone(uint64_t now_us) {
	std::deque<Done> all;
	{
		const std::scoped_lock lock(m_lock);
		std::swap(all, m_done);
	}
	for (auto& done: all) {
		const auto at = std::ranges::find(m_entries, done.id, &Entry::id);
		if (at == m_entries.end() || at->gone) { // the controller has left meanwhile
			if (done.handle != XR_NULL_HANDLE) {
				m_runtime->Calls().DestroyRenderModelEXT(done.handle);
			}
			if (at != m_entries.end()) {
				m_entries.erase(at);
			}
			continue;
		}
		Entry& entry   = *at;
		entry.pending  = false;
		entry.why      = std::move(done.why);
		entry.model    = std::move(done.model);
		entry.key      = done.key;
		entry.nodes    = done.nodes;
		entry.took_ms  = done.took_ms;
		entry.again_in = done.later ? std::clamp(entry.again_in * 2, AGAIN_US, MOST_AGAIN_US) : 0;
		entry.again_at = std::exchange(entry.twice, false) ? now_us : done.later ? now_us + entry.again_in : 0;
		if (done.handle == XR_NULL_HANDLE) {
			continue;
		}
		entry.handle = done.handle;
		const XrRenderModelSpaceCreateInfoEXT info {XR_TYPE_RENDER_MODEL_SPACE_CREATE_INFO_EXT, nullptr, entry.handle};
		if (const XrResult r = m_runtime->Calls().CreateRenderModelSpaceEXT(m_session, &info, &entry.space); XR_FAILED(r)) {
			entry.space = XR_NULL_HANDLE;
			entry.model.reset();
			entry.why = Failed("xrCreateRenderModelSpaceEXT", r);
			Drop(entry);
			continue;
		}
		FindHand(entry);
	}
}

// The headset's list, and what is new in it. A controller that comes back has a new number there, and its file is known still.
void HandModels::AskMoving(uint64_t now_us) {
	const auto&                                                   xr = m_runtime->Calls();
	const XrInteractionRenderModelIdsEnumerateInfoEXT             about {XR_TYPE_INTERACTION_RENDER_MODEL_IDS_ENUMERATE_INFO_EXT};
	std::array<XrRenderModelIdEXT, MOST_LISTED>                   ids   = {};
	uint32_t                                                      count = 0;
	const XrResult r = xr.EnumerateInteractionRenderModelIdsEXT(m_session, &about, static_cast<uint32_t>(ids.size()), &count, ids.data());
	m_list_at        = now_us + AGAIN_US;
	m_list_why       = XR_FAILED(r) ? Failed("xrEnumerateInteractionRenderModelIdsEXT", r) : "";
	if (XR_FAILED(r)) {
		return;
	}
	const auto all = std::span(ids).first(std::min<size_t>(count, ids.size()));
	for (auto at = m_entries.begin(); at != m_entries.end();) {
		if (std::ranges::find(all, at->id) != all.end()) {
			at->handle != XR_NULL_HANDLE ? FindHand(*at) : void();
			++at;
			continue;
		}
		Drop(*at);
		at->gone = true;
		at->model.reset();
		at = at->pending ? at + 1 : m_entries.erase(at); // (the thread is at it: TakeDone)
	}
	for (const auto id: all) {
		if (id != XR_NULL_RENDER_MODEL_ID_EXT && std::ranges::find(m_entries, id, &Entry::id) == m_entries.end()) {
			Load(m_entries.emplace_back(Entry {.id = id}));
		}
	}
}

bool HandModels::HasModel(size_t hand) const {
	return std::ranges::any_of(m_entries, [&](const Entry& e) { return e.hand == static_cast<int>(hand) && e.model != nullptr; });
}

// False: the headset has said that there is none, and it is of no use to wait for it.
bool HandModels::MayCome(size_t hand) const {
	const auto of = std::ranges::find(m_entries, static_cast<int>(hand), &Entry::hand);
	return m_way != Runtime::Models::None && (of == m_entries.end() || of->pending || of->again_at != 0 || of->why.empty());
}

void HandModels::Ask(const ControllersNow& now, uint64_t now_us) {
	const bool others = std::exchange(m_others, false);
	if (m_way == Runtime::Models::Moving) {
		const bool lacks = (now.hands[LEFT].sure && !HasModel(LEFT)) || (now.hands[RIGHT].sure && !HasModel(RIGHT));
		if (others || (lacks && now_us >= m_list_at)) {
			AskMoving(now_us);
		}
		for (auto& entry: m_entries) {
			if (!entry.pending && entry.again_at != 0 && now_us >= entry.again_at) {
				Load(entry);
			}
		}
		return;
	}
	for (size_t i = 0; i < m_entries.size(); i++) {
		Entry& entry = m_entries[i];
		if (!entry.pending && now.hands[i].sure && (others || entry.again_at != 0 || (entry.model == nullptr && entry.why.empty())) && (others || now_us >= entry.again_at)) {
			Load(entry);
		} else if (others) {
			entry.again_at = now_us; // as soon as it is there
			entry.twice    = entry.pending;
		}
	}
}

HandModels::Placed& HandModels::Next(size_t hand, const std::shared_ptr<const HandModel>& model) {
	if (m_count == m_placed.size()) {
		m_placed.emplace_back();
	}
	Placed& placed = m_placed[m_count++];
	placed.hand    = hand;
	placed.model   = model;
	return placed;
}

// False: it is not where the headset can see it.
bool HandModels::Place(Entry& entry, const ControllersNow& now, XrSpace seat, XrTime time) {
	const auto hand = static_cast<size_t>(entry.hand);
	if (m_way == Runtime::Models::Whole) {
		if (!now.hands[hand].sure) {
			return false;
		}
		Placed& placed = Next(hand, entry.model);
		PlaceJoints(*entry.model, KytyLink::Of(*now.hands[hand].grip), {}, placed.places, placed.hidden);
		return true;
	}
	const auto& xr    = m_runtime->Calls();
	const auto  where = Locate(xr, entry.space, seat, time, PLACED | TRACKED);
	if (!where) {
		return false;
	}
	m_moved.assign(entry.nodes, {});
	m_states.assign(entry.nodes, {ToXr({}), XR_TRUE});
	const XrRenderModelStateGetInfoEXT about {XR_TYPE_RENDER_MODEL_STATE_GET_INFO_EXT, nullptr, time};
	XrRenderModelStateEXT              state {XR_TYPE_RENDER_MODEL_STATE_EXT, nullptr, entry.nodes, m_states.data()};
	if (entry.nodes != 0 && XR_SUCCEEDED(xr.GetRenderModelStateEXT(entry.handle, &about, &state))) {
		for (size_t i = 0; i < m_moved.size(); i++) {
			const Pose  pose = FromXr(m_states[i].nodePose);
			const auto& p    = pose.position;
			// One that cannot be is left out, and that part rests.
			m_moved[i] = {.pose = SAME, .rests = !IsRight(pose) || std::hypot(p[0], p[1], p[2]) > MOST_MOVED_M, .hidden = m_states[i].isVisible != XR_TRUE};
			if (!m_moved[i].rests) {
				m_moved[i].pose = KytyLink::Of(pose);
			}
		}
	}
	Placed& placed = Next(hand, entry.model);
	PlaceJoints(*entry.model, KytyLink::Of(*where), m_moved, placed.places, placed.hidden);
	return true;
}

void HandModels::PlacePlain(size_t hand, const ControllersNow::Hand& now) {
	if (m_plain == nullptr) {
		m_plain = std::make_shared<HandModel>(PlainHand());
	}
	Placed& placed = Next(hand, m_plain);
	PlacePlainHand(*now.grip, now.aim.value_or(*now.grip), placed.places, placed.hidden);
}

std::string HandModels::WhyPlain(size_t hand) const {
	if (m_way == Runtime::Models::None) {
		return m_none;
	}
	bool unknown = false;
	for (const auto& entry: m_entries) {
		if (entry.hand == static_cast<int>(hand) || (entry.hand < 0 && !entry.why.empty())) {
			return entry.why.empty() ? "its model is not read yet" : entry.why;
		}
		unknown = unknown || (entry.hand < 0 && !entry.gone);
	}
	return !m_list_why.empty() ? m_list_why : unknown ? "the headset does not say which hand its models are for" : "the headset names no model of it";
}

void HandModels::Say(size_t hand, const std::string& text) {
	if (text != m_said[hand]) {
		m_said[hand] = text;
		m_news.push_back(std::string(NAMES[hand]) + ": " + (m_way == Runtime::Models::None && m_none == "that is wanted" ? "" : "the headset's own model was asked for, and ") + text);
	}
}

void HandModels::Follow(const ControllersNow& now, XrSpace seat, XrTime time, uint64_t now_us) {
	m_count = 0;
	if (m_runtime == nullptr) {
		m_hands = {};
		return;
	}
	if (m_way != Runtime::Models::None) {
		TakeDone(now_us);
		Ask(now, now_us);
	}
	std::array<bool, 2> has  = {};
	std::array<bool, 2> seen = {};
	std::array<size_t, 2> count = {};
	for (auto& entry: m_entries) {
		if (entry.hand < 0 || entry.model == nullptr || count[static_cast<size_t>(entry.hand)] == MOST_MODELS / 2) {
			continue;
		}
		const auto hand = static_cast<size_t>(entry.hand);
		has[hand]       = true;
		count[hand]++;
		if (Place(entry, now, seat, time)) {
			seen[hand]        = true;
			const auto& model = *entry.model;
			char        text[200];
			std::snprintf(text, sizeof(text), "it is shown: %zu triangles in %zu parts, %zu pictures, %zu KB, read in %u ms; %u parts can move", model.Triangles(), model.parts.size(), model.pictures.size(),
			              model.Bytes() / 1024, entry.took_ms, entry.nodes);
			Say(hand, text + (model.notes.empty() ? std::string() : ". Left out: " + model.notes));
		}
	}
	for (size_t i = 0; i < 2; i++) {
		m_hands[i] = seen[i] ? Hand::Seen : Hand::Away;
		if (has[i] || !now.hands[i].sure) {
			m_since[i] = has[i] ? 0 : m_since[i];
			continue;
		}
		m_since[i] = m_since[i] == 0 ? now_us : m_since[i];
		if (now_us - m_since[i] < PATIENCE_US && MayCome(i)) {
			m_hands[i] = Hand::Waits;
			continue;
		}
		PlacePlain(i, now.hands[i]);
		m_hands[i] = Hand::Seen;
		Say(i, "the app's plain shape is shown: " + WhyPlain(i));
	}
}

} // namespace KytyLink
