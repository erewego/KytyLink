#include "ui-raster.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {
void Check(bool right, const char* what) {
	if (!right) {
		std::fprintf(stderr, "raster: %s\n", what);
		std::abort();
	}
}

struct Colour {
	float c[4];
};

Colour Unpack(uint32_t p) {
	return {{static_cast<float>(p & 255), static_cast<float>(p >> 8 & 255), static_cast<float>(p >> 16 & 255), static_cast<float>(p >> 24)}};
}
} // namespace

Raster::Raster() {
	ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
}

Raster::~Raster() {
	for (ImTextureData* t: ImGui::GetPlatformIO().Textures) {
		if (t->TexID != ImTextureID_Invalid) {
			t->SetTexID(ImTextureID_Invalid);
			t->SetStatus(ImTextureStatus_Destroyed);
		}
	}
}

size_t Raster::Bytes() const {
	size_t all = 0;
	for (const auto& t: m_textures) {
		all += t->pixels.size() * 4;
	}
	return all;
}

void Raster::Copy(ImTextureData* from, Texture& to) {
	Check(from->Format == ImTextureFormat_RGBA32, "format");
	to.width  = from->Width;
	to.height = from->Height;
	to.pixels.resize(static_cast<size_t>(to.width) * static_cast<size_t>(to.height));
	std::memcpy(to.pixels.data(), from->GetPixels(), to.pixels.size() * 4);
}

void Raster::Textures(ImDrawData* data) {
	if (data->Textures == nullptr) {
		return;
	}
	for (ImTextureData* t: *data->Textures) {
		if (t->Status == ImTextureStatus_WantCreate) {
			Check(t->TexID == ImTextureID_Invalid, "made twice");
			m_textures.push_back(std::make_unique<Texture>());
			Copy(t, *m_textures.back());
			t->SetTexID(static_cast<ImTextureID>(reinterpret_cast<uintptr_t>(m_textures.back().get())));
			t->SetStatus(ImTextureStatus_OK);
		} else if (t->Status == ImTextureStatus_WantUpdates) {
			Copy(t, *reinterpret_cast<Texture*>(static_cast<uintptr_t>(t->TexID)));
			t->SetStatus(ImTextureStatus_OK);
		} else if (t->Status == ImTextureStatus_WantDestroy && t->UnusedFrames > 2) {
			const auto* gone = reinterpret_cast<Texture*>(static_cast<uintptr_t>(t->TexID));
			std::erase_if(m_textures, [&](const auto& have) { return have.get() == gone; });
			t->SetTexID(ImTextureID_Invalid);
			t->SetStatus(ImTextureStatus_Destroyed);
		}
	}
}

void Raster::Draw(ImDrawData* data, int width, int height, uint32_t ground, std::vector<uint32_t>& picture) {
	Textures(data);
	picture.assign(static_cast<size_t>(width) * static_cast<size_t>(height), ground);
	for (const ImDrawList* list: data->CmdLists) {
		for (const ImDrawCmd& cmd: list->CmdBuffer) {
			const auto* texture = reinterpret_cast<const Texture*>(static_cast<uintptr_t>(cmd.GetTexID()));
			Check(std::any_of(m_textures.begin(), m_textures.end(), [&](const auto& t) { return t.get() == texture; }), "a texture that is not there");
			const int left   = std::max(static_cast<int>(cmd.ClipRect.x), 0);
			const int top    = std::max(static_cast<int>(cmd.ClipRect.y), 0);
			const int right  = std::min(static_cast<int>(cmd.ClipRect.z), width);
			const int bottom = std::min(static_cast<int>(cmd.ClipRect.w), height);
			for (unsigned i = 0; i + 2 < cmd.ElemCount; i += 3) {
				const ImDrawVert* v[3];
				for (unsigned k = 0; k < 3; k++) {
					v[k] = &list->VtxBuffer[static_cast<int>(list->IdxBuffer[static_cast<int>(cmd.IdxOffset + i + k)] + cmd.VtxOffset)];
				}
				const auto  edge = [](const ImVec2& a, const ImVec2& b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); };
				const float area = edge(v[0]->pos, v[1]->pos, v[2]->pos.x, v[2]->pos.y);
				if (area == 0 || !std::isfinite(area)) {
					Check(std::isfinite(area), "a corner that is not a number");
					continue;
				}
				const int x0 = std::max(left, static_cast<int>(std::floor(std::min({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x}))));
				const int x1 = std::min(right, static_cast<int>(std::ceil(std::max({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x}))) + 1);
				const int y0 = std::max(top, static_cast<int>(std::floor(std::min({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y}))));
				const int y1 = std::min(bottom, static_cast<int>(std::ceil(std::max({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y}))) + 1);
				// A pixel on an edge belongs to one of the two triangles only, or it would be blended twice.
				const auto owns = [&](const ImVec2& a, const ImVec2& b, float w) {
					const float dx = (b.x - a.x) * (area < 0 ? -1.0f : 1.0f);
					const float dy = (b.y - a.y) * (area < 0 ? -1.0f : 1.0f);
					return w > 0 || (w == 0 && (dy < 0 || (dy == 0 && dx > 0)));
				};
				const Colour colour[3] = {Unpack(v[0]->col), Unpack(v[1]->col), Unpack(v[2]->col)};
				for (int y = y0; y < y1; y++) {
					for (int x = x0; x < x1; x++) {
						const float px = static_cast<float>(x) + 0.5f;
						const float py = static_cast<float>(y) + 0.5f;
						const float a  = edge(v[1]->pos, v[2]->pos, px, py) / area;
						const float b  = edge(v[2]->pos, v[0]->pos, px, py) / area;
						const float c  = edge(v[0]->pos, v[1]->pos, px, py) / area;
						if (!owns(v[1]->pos, v[2]->pos, a) || !owns(v[2]->pos, v[0]->pos, b) || !owns(v[0]->pos, v[1]->pos, c)) {
							continue;
						}
						const float s     = (a * v[0]->uv.x + b * v[1]->uv.x + c * v[2]->uv.x) * static_cast<float>(texture->width) - 0.5f;
						const float t     = (a * v[0]->uv.y + b * v[1]->uv.y + c * v[2]->uv.y) * static_cast<float>(texture->height) - 0.5f;
						const int   s0    = static_cast<int>(std::floor(s));
						const int   t0    = static_cast<int>(std::floor(t));
						const float fs    = s - static_cast<float>(s0);
						const float ft    = t - static_cast<float>(t0);
						const auto  texel = [&](int tx, int ty) {
							tx = std::clamp(tx, 0, texture->width - 1);
							ty = std::clamp(ty, 0, texture->height - 1);
							return Unpack(texture->pixels[static_cast<size_t>(ty) * static_cast<size_t>(texture->width) + static_cast<size_t>(tx)]);
						};
						const Colour around[4] = {texel(s0, t0), texel(s0 + 1, t0), texel(s0, t0 + 1), texel(s0 + 1, t0 + 1)};
						float        out[4];
						for (int k = 0; k < 4; k++) {
							const float from = (around[0].c[k] * (1 - fs) + around[1].c[k] * fs) * (1 - ft) + (around[2].c[k] * (1 - fs) + around[3].c[k] * fs) * ft;
							out[k]           = from / 255 * (a * colour[0].c[k] + b * colour[1].c[k] + c * colour[2].c[k]);
						}
						uint32_t&    pixel = picture[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
						const Colour under = Unpack(pixel);
						const float  cover = out[3] / 255;
						uint32_t     sum   = 0;
						for (int k = 0; k < 3; k++) {
							sum |= static_cast<uint32_t>(std::clamp(out[k] * cover + under.c[k] * (1 - cover) + 0.5f, 0.0f, 255.0f)) << (8 * k);
						}
						pixel = sum | 0xFF000000u;
					}
				}
			}
		}
	}
}
