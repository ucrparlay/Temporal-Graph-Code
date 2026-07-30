#include <iostream>
#include <string>

#include "glog/logging.h"
#include "grpc++/grpc++.h"
#include "proto/tgdb_service.grpc.pb.h"

using grpc::Channel;
using grpc::ClientContext;
using grpc::Status;

using namespace tgdb_service;

namespace client {

/**
 * This is currently not used, and is here more as an example. For a more
 * extensive client example, take a look at the LinkBench gRPC Java client at:
 * https://github.com/jmftrindade/linkbench_bkp/blob/master/src/main/java/edu/mit/csail/tgdb/TGDBClient.java
 */
class TGDBStoreClient {
 public:
  TGDBStoreClient(std::shared_ptr<Channel> channel)
      : stub_(TGDBStore::NewStub(channel)) {}

  // Initialize.
  std::string Initialize() {
    InitializeRequest req;
    InitializeResponse resp;

    ClientContext ctx;

    // Synchronous RPC.
    Status status = stub_->Initialize(&ctx, req, &resp);

    if (!status.ok()) {
      LOG(ERROR) << status.error_code() << ":" << status.error_message()
                 << std::endl;
      return "RPC failed";
    }

    return "Initialize RPC successful.";
  }

 private:
  std::unique_ptr<TGDBStore::Stub> stub_;
};

}  // namespace client

int main(int argc, char* argv[]) {
  google::InitGoogleLogging(argv[0]);
  std::string address("localhost:50051");

  client::TGDBStoreClient client(
      grpc::CreateChannel(address, grpc::InsecureChannelCredentials()));

  LOG(INFO) << "Client connected to " << address << std::endl;
  std::cout << client.Initialize() << std::endl;

  return 0;
}
