#include "controller_profile.h"
#include <cassert>
int main() {
 using namespace vl;
 assert(controllerInputContext(false).at("gamepadTypes").empty());
 const auto requested=controllerInputContext(true).at("gamepadTypes");
 assert(requested.is_array() && requested.size()==1 && requested[0]=="DUALSHOCK_4");
 assert(controllerProfileRejected(400)&&controllerProfileRejected(422));
 assert(!controllerProfileRejected(200)&&!controllerProfileRejected(401)&&!controllerProfileRejected(403)&&!controllerProfileRejected(500)&&!controllerProfileRejected(0));
}
