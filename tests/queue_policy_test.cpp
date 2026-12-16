#include "queue_policy.h"
#include <cassert>
using namespace vl;
int main(){
 assert(!queueExpired(100,100+kQueueTimeoutUs-1));
 assert(queueExpired(100,100+kQueueTimeoutUs));
 assert(!queueExpired(100,99));
 assert(queueRetryMs(-1)==1500&&queueRetryMs(1)==500&&queueRetryMs(5500)==5500&&queueRetryMs(100000)==60000);
 assert(queueMessage(1,0,181000000)=="Luna queue: position 1 | 3:01");
 assert(queueMessage(-1,0,0)=="Waiting for a Luna server | 0:00");
}
