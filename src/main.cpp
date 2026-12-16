// Entry point. The application itself lives in app.h and the app_*.cpp files.
#include "app.h"

extern "C" {
unsigned int _pthread_stack_default_user = 512 * 1024;
int _newlib_heap_size_user = 128 * 1024 * 1024;
}

int main() {
	static vl::app::App app;
	app.run();
	return 0;
}
