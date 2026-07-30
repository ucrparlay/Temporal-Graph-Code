#include <iostream>
#include <memory>
#include <shared_mutex>
#include <string>
#include <vector>

#include "core/TemporalEdge.h"
#include "glog/logging.h"
#include "grpc++/grpc++.h"
#include "prometheus/counter.h"
#include "prometheus/exposer.h"
#include "prometheus/registry.h"
#include "proto/tgdb_service.grpc.pb.h"
#include "store/TemporalGraphStore.h"

using grpc::Server;
using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::Status;

using namespace core;
using namespace store;
using namespace tgdb_service;

namespace server {

class TGDBStoreServiceImpl final : public TGDBStore::Service {
 public:
  explicit TGDBStoreServiceImpl(const std::vector<TemporalEdge>& initial_edges)
      : store_(), mu_() {
    if (initial_edges.size() > 0) {
      store_.AddEdges(initial_edges);
    }
  }

  // ---------- NodeStore API ----------
  // AddVertex.
  Status AddVertex(ServerContext* ctx, const AddVertexRequest* req,
                   AddVertexResponse* resp) override {
    LOG(INFO) << "Received AddVertex request, answering OK" << std::endl;

    return Status::OK;
  }

  // AddVertices.
  Status AddVertices(ServerContext* ctx, const AddVerticesRequest* req,
                     AddVerticesResponse* resp) override {
    LOG(INFO) << "Received AddVertices request, answering OK" << std::endl;

    return Status::OK;
  }

  // GetVertex.
  Status GetVertex(ServerContext* ctx, const GetVertexRequest* req,
                   GetVertexResponse* resp) override {
    LOG(INFO) << "Received GetVertex request, answering OK" << std::endl;

    auto id = req->id();
    auto type = req->type();

    // FIXME: actually fetch the vertex from graph store.
    resp->mutable_vertex()->set_id(id);
    resp->mutable_vertex()->set_type(type);

    return Status::OK;
  }

  // ---------- LinkStore API ----------
  // Initialize.
  Status Initialize(ServerContext* ctx, const InitializeRequest* req,
                    InitializeResponse* resp) override {
    LOG(INFO)
        << "Received Initialize request, clearing store in-memory contents..."
        << std::endl;

    {
      std::lock_guard<std::shared_timed_mutex> write_lock(mu_);
      store_.Reset();
    }

    LOG(INFO) << "Done. Answering OK." << std::endl;

    return Status::OK;
  }

  // Close.
  Status Close(ServerContext* ctx, const CloseRequest* req,
               CloseResponse* resp) override {
    LOG(INFO) << "Received Close request, answering OK" << std::endl;

    return Status::OK;
  }

  // ClearErrors.
  Status ClearErrors(ServerContext* ctx, const ClearErrorsRequest* req,
                     ClearErrorsResponse* resp) override {
    LOG(INFO) << "Received ClearErrors request, answering OK" << std::endl;

    return Status::OK;
  }

  // AddEdge.
  Status AddEdge(ServerContext* ctx, const AddEdgeRequest* req,
                 AddEdgeResponse* resp) override {
    const auto& edge = req->edge();

    LOG(INFO) << "Received AddEdge request." << std::endl;

    // We only process edges with data payload.
    if (!edge.has_properties()) {
      LOG(INFO) << "Edge has no properties, returning." << std::endl;
      return Status::OK;
    }

    LOG(INFO) << "About to add edge..." << std::endl;

    time_t start_time = edge.start_time();

    // If end_time is not present, we use start_time.
    // XXX: Should use +INF instead?
    time_t end_time = edge.end_time() == 0 ? start_time : edge.end_time();

    // XXX: This is completely ignoring the "data" payload.
    TemporalEdge t_edge(core::Edge(edge.src_id(), edge.dst_id()), start_time,
                        end_time);

    {
      std::lock_guard<std::shared_timed_mutex> write_lock(mu_);
      store_.AddEdge(t_edge);
    }

    LOG(INFO) << "Added temporal edge " << t_edge << std::endl;

    return Status::OK;
  }

  // AddEdges.
  Status AddEdges(ServerContext* ctx, const AddEdgesRequest* req,
                  AddEdgesResponse* resp) override {
    size_t size = req->edges_size();

    if (size == 0) {
      LOG(INFO) << "Received empty AddEdges request, returning." << std::endl;
      return Status::OK;
    }

    LOG(INFO) << "Received AddEdges request, processing..." << std::endl;

    std::vector<TemporalEdge> edges;
    edges.reserve(size);

    // TODO: cilk_for instead?
    for (const auto& edge : req->edges()) {
      // Need to have time set in the properties.
      if (!edge.has_properties()) {
        continue;
      }

      // TODO: store edge's data payload.
      time_t start_time = edge.start_time();

      // If end_time is not present, we use start_time.
      // XXX: Should use +INF instead?
      time_t end_time = edge.end_time() == 0 ? start_time : edge.end_time();

      TemporalEdge t_edge(core::Edge(edge.src_id(), edge.dst_id()), start_time,
                          end_time);
      edges.push_back(t_edge);
    }

    {
      std::lock_guard<std::shared_timed_mutex> write_lock(mu_);
      store_.AddEdges(edges);
    }

    return Status::OK;
  }

  // GetEdge.
  Status GetEdge(ServerContext* ctx, const GetEdgeRequest* req,
                 GetEdgeResponse* resp) override {
    LOG(INFO) << "Received GetEdge request, answering OK" << std::endl;

    auto src_id = req->src_id();
    auto type = req->type();
    auto dst_id = req->dst_id();

    {
      std::shared_lock<std::shared_timed_mutex> read_lock(mu_);
      // FIXME: actually fetch the edge from graph store.
    }

    resp->mutable_edge()->set_src_id(src_id);
    resp->mutable_edge()->set_type(type);
    resp->mutable_edge()->set_dst_id(dst_id);

    return Status::OK;
  }

  // GetEdges.
  Status GetEdges(ServerContext* ctx, const GetEdgesRequest* req,
                  GetEdgesResponse* resp) override {
    LOG(INFO) << "Received GetEdges request, answering OK" << std::endl;

    {
      std::shared_lock<std::shared_timed_mutex> read_lock(mu_);
      // FIXME: actually fetch the edge from graph store.
    }

    return Status::OK;
  }

  // GetEdgesBySrcId.
  Status GetEdgesBySrcId(ServerContext* ctx, const GetEdgesBySrcIdRequest* req,
                         GetEdgesBySrcIdResponse* resp) override {
    LOG(INFO) << "Received GetEdgesBySrcId request, answering OK" << std::endl;

    return Status::OK;
  }

 private:
  TemporalGraphStore store_;

  // Consider a shared_timed_mutex instead if read operations are expensive:
  // https://stackoverflow.com/questions/14306797/c11-equivalent-to-boost-shared-mutex/45580208#45580208
  std::shared_timed_mutex mu_;
};

}  // namespace server

void RunServer() {
  std::string address("0.0.0.0:50051");

  // TODO: Load db from a file.
  std::vector<TemporalEdge> edges = {TemporalEdge(core::Edge(1, 2), 1, 2),
                                     TemporalEdge(core::Edge(2, 3), 2, 4)};

  server::TGDBStoreServiceImpl service(edges);

  ServerBuilder builder;
  builder.AddListeningPort(address, grpc::InsecureServerCredentials());

  // Synchronous service instance.
  builder.RegisterService(&service);
  std::unique_ptr<Server> server(builder.BuildAndStart());
  std::cerr << "Listening on " << address << std::endl;

  // NOTE: Some other thread must be responsible for server shutdown.
  server->Wait();
}

int main() {
  // Start out a Prometheus server for metrics monitoring.
  using namespace prometheus;
  std::cout << "Starting up Prometheus instance..." << std::endl;
  Exposer exposer{"127.0.0.1:8080"};
  auto registry = std::make_shared<Registry>();
  auto& counter_family = BuildCounter()
                             .Name("tgdb_time_running_seconds")
                             .Help("How many seconds is this server running?")
                             .Labels({{"label", "value"}})
                             .Register(*registry);
  auto& second_counter = counter_family.Add(
      {{"another_label", "value"}, {"yet_another_label", "value"}});
  auto& minute_counter = counter_family.Add({{"dog", "woof"}});
  exposer.RegisterCollectable(registry);

  // FIXME:
  std::cout << "Incrementing example counters..." << std::endl;
  second_counter.Increment();
  minute_counter.Increment(60);

  // Start our TGDB server and listen for connections.
  std::cout << "Starting up TGDB server..." << std::endl;
  RunServer();

  return 0;
}
