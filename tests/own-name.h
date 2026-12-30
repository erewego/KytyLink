#ifndef KYTYLINK_TESTS_OWN_NAME_H_
#define KYTYLINK_TESTS_OWN_NAME_H_

#include <random>
#include <string>

// For a file or folder where the test was started: another run may be there at the same time, and would take it away. Not the process's number: two containers
// that share a folder have the same ones.
inline std::string OwnName(const std::string& name) {
	static const std::string RUN = [] {
		std::random_device any;
		return "-" + std::to_string(any()) + "-" + std::to_string(any());
	}();
	return name + RUN;
}

#endif // KYTYLINK_TESTS_OWN_NAME_H_
