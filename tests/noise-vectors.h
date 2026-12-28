#ifndef KYTYLINK_TESTS_NOISE_VECTORS_H_
#define KYTYLINK_TESTS_NOISE_VECTORS_H_

#include <array>

// Published values of the Noise protocol for the two patterns that are used here, from cacophony (https://github.com/haskell-cryptography/cacophony,
// vectors/cacophony.txt, dedicated to the public domain by the Unlicense). Messages 1 and 2 are the handshake, the others go to and fro after it.
struct NoiseVector {
	struct Message {
		const char* payload;
		const char* ciphertext;
	};

	const char*            protocol_name;
	const char*            prologue;
	const char*            psk; // null: none
	const char*            init_static;
	const char*            resp_static;
	const char*            init_ephemeral;
	const char*            resp_ephemeral;
	const char*            handshake_hash;
	std::array<Message, 6> messages;
};

inline constexpr NoiseVector NOISE_VECTORS[] = {
    {"Noise_NNpsk0_25519_ChaChaPoly_BLAKE2b",
     "4a6f686e2047616c74",
     "54686973206973206d7920417573747269616e20706572737065637469766521",
     nullptr,
     nullptr,
     "893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a",
     "bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b",
     "ed5e9692d0ab507b6c2beec3f584fd5b127817a9d20b26cd50aa72c507260fa31aa7d88dd3723316338af37ce0b4cfb2923aeb848bbf2b934911306f"
     "01ffc963",
     {{{"4c756477696720766f6e204d69736573",
        "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c7944ed63df2f5a12aee1185ee9c50305f2ecf12421dcb53c047a63b784cf"
        "7c54a105"},
       {"4d757272617920526f746862617264",
        "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088430e0fe7d5c0c9b92f7478716c8852f1b4f389edb75e3ebe546fafafd5"
        "b6f0f7"},
       {"462e20412e20486179656b",
        "0fe04b26dcfbb69f8a6a94c61f1a26ef88769218d32f5d17c068a6"},
       {"4361726c204d656e676572",
        "2239e0c540c01f09eb1f4cc5258fd5acfefff18a5a3773f21b7bfe"},
       {"4a65616e2d426170746973746520536179",
        "f216cb03d30fb8af1e561fe02a07552d09b416e27a75e62c77d193718b0bdaae9f"},
       {"457567656e2042f6686d20766f6e2042617765726b",
        "6e8baf98b944184dd7dc5ef14d8108cbeca626de118a5460f3308e294d61e17238bce29bd9"}}}},
    {"Noise_IK_25519_ChaChaPoly_BLAKE2b",
     "4a6f686e2047616c74",
     nullptr,
     "e61ef9919cde45dd5f82166404bd08e38bceb5dfdfded0a34c8df7ed542214d1",
     "4a3acbfdb163dec651dfa3194dece676d437029c62a408b4c5ea9114246e4893",
     "893e28b9dc6ca8d611ab664754b8ceb7bac5117349a4439a6b0569da977c464a",
     "bbdb4cdbd309f1a1f2e1456967fe288cadd6f712d65dc7b7793d5e63da6b375b",
     "1c8fa891cb414fedba6daa7c6f4ae0a6d98e5f9768cc9cecd27e805614943ee9c8a1b27fbfb76dc197255c8aa69f6b4285c423840b8bedf45e652ca6"
     "4f797d81",
     {{{"4c756477696720766f6e204d69736573",
        "ca35def5ae56cec33dc2036731ab14896bc4c75dbb07a61f879f8e3afa4c7944ba83a447b38c83e327ad936929812f624884847b7831e95e197b2f79"
        "7088efdd2f88f1db7e1fb0e99c64419097af91cee64e470f4b6fcd9298ce0b56fe20f86e13bf70439c538e3602a7127af71a29cc"},
       {"4d757272617920526f746862617264",
        "95ebc60d2b1fa672c1f46a8aa265ef51bfe38e7ccb39ec5be34069f1448088439f069b267a06b3de3ecb1043bcb098e9af91d9c64748d998c7b47890"
        "871571"},
       {"462e20412e20486179656b",
        "cd54383060e7a28434cca27fb1cc524cfbabeb18181589df219d07"},
       {"4361726c204d656e676572",
        "a856d3bf0246bfc476c655009cd1ed677b8dcc5b349ae8ef2a05f2"},
       {"4a65616e2d426170746973746520536179",
        "49063084b2c51f098337cb8a13739ac848f907e67cfb2cc8a8b60586467aa02fc7"},
       {"457567656e2042f6686d20766f6e2042617765726b",
        "8b9709d23b47e4639df7678d7a21741eba4ef1e9c60383001c7435549c20f9d56f30e935d3"}}}},
};

#endif // KYTYLINK_TESTS_NOISE_VECTORS_H_
