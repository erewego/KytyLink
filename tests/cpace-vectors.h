#ifndef KYTYLINK_TESTS_CPACE_VECTORS_H_
#define KYTYLINK_TESTS_CPACE_VECTORS_H_

#include <string_view>

// The published values of draft-irtf-cfrg-cpace-21 for ristretto255 with SHA-512, first speaker and second speaker: appendix B.3, and A.1.2 for the lengths.
namespace CpaceVectors {

inline constexpr std::string_view PRS = "50617373776f7264";
inline constexpr std::string_view CI = "0b415f696e69746961746f720b425f726573706f6e646572";
inline constexpr std::string_view SID = "7e4b4791d6a8ef019b936c79fb7f2c57";
inline constexpr std::string_view G = "222b6b195fe84b1652badb6f6a3ae3d24341e7306967f0b8115b40d5698c7e56";
inline constexpr std::string_view YA = "da3d23700a9e5699258aef94dc060dfda5ebb61f02a5ea77fad53f4ff0976d08";
inline constexpr std::string_view ADA = "414461";
inline constexpr std::string_view SHARE_A = "d6bac480f2c386c394efc7c47adb9925dcd2630b64f240c50f8d0eec482b9157";
inline constexpr std::string_view YB = "d2316b454718c35362d83d69df6320f38578ed5984651435e2949762d900b80d";
inline constexpr std::string_view ADB = "414462";
inline constexpr std::string_view SHARE_B = "3ea7e0b19560d7c0b0f5734f63b955286dfa8232b5ebe63324e2d9e7433f7258";
inline constexpr std::string_view K = "80b69a8a76457ab6a4d7f887a4bf6b55a2f80ac19c333f917a05fc9887c8b40f";
inline constexpr std::string_view ISK_IR = "b69effbf61b51d56401c0f65601abe428de8206feaaf0e32198896dcae7b35cd2b38950a39dfd5d4a79164614c2984f7daa460b588c1e80c3fa2068af7900447";
inline constexpr std::string_view SID_OUT_IR = "bb1c449b35f0ea79a65c209f329a693d475e0ce2387bed9fe4b78f60b2a27c219813fb2cfe175ef40d2222d9261e66da7d78f7c55a303b1b8611dcdfab880c47";
inline constexpr std::string_view SCALAR = "7cd0e075fa7955ba52c02759a6c90dbbfc10e6d40aea8d283e407d88cf538a05";
inline constexpr std::string_view POINT = "2c3c6b8c4f3800e7aef6864025b4ed79bd599117e427c41bd47d93d654b4a51c";
inline constexpr std::string_view PRODUCT = "7c13645fe790a468f62c39beb7388e541d8405d1ade69d1778c5fe3e7f6b600e";
inline constexpr std::string_view NO_POINT = "2b3c6b8c4f3800e7aef6864025b4ed79bd599117e427c41bd47d93d654b4a51c";
inline constexpr std::string_view NEUTRAL = "0000000000000000000000000000000000000000000000000000000000000000";
inline constexpr std::string_view PREPENDED_127 =
    "7f000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e"
    "3f404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f606162636465666768696a6b6c6d6e6f707172737475767778797a7b7c7d7e";
inline constexpr std::string_view PREPENDED_128 =
    "8001000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d"
    "3e3f404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f606162636465666768696a6b6c6d6e6f707172737475767778797a7b7c7d"
    "7e7f";

} // namespace CpaceVectors

#endif // KYTYLINK_TESTS_CPACE_VECTORS_H_
