# The service's and the title's end of docs/SERVICE.md.
target_sources(kytylink_transport PRIVATE
	transport/handOver.cpp transport/handOver.h
	transport/localSocket.cpp transport/localSocket.h)
target_sources(kytylink_host PRIVATE
	session/titleAtService.cpp session/titleAtService.h)
