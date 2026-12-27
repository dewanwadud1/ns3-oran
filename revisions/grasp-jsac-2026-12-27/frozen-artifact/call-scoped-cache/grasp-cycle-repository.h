#pragma once
// A call-local, read-only view. No cache entry survives a Filter call.
// The ns-3 controller runs synchronously: telemetry/control actuation does not
// interleave within Filter. Logging writes do not modify the queried state.
#include "ns3/oran-data-repository.h"
#include <array>
#include <chrono>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <tuple>
#include <utility>

namespace ns3::graspcache
{
inline thread_local bool enabled=true;
inline thread_local bool profiling=false;
using Clock=std::chrono::steady_clock;
struct Metric { uint64_t requests=0,misses=0,hits=0; double rawUs=0,inclusiveUs=0; };
using Profile=std::map<std::string,Metric>;
inline thread_local Profile lastProfile;
using Repository=OranDataRepository;
using Ids=decltype(std::declval<Repository&>().GetNrUeE2NodeIds());
using UeInfo=decltype(std::declval<Repository&>().GetNrUeCellInfo(0));
using GnbInfo=decltype(std::declval<Repository&>().GetNrGnbCellInfo(0));
using Reports=decltype(std::declval<Repository&>().GetNrUeRsrpRsrq(0));
using Positions=decltype(std::declval<Repository&>().GetNodePositions(0,Time(),Time(),0));
using PositionKey=std::tuple<uint64_t,int64_t,int64_t,uint64_t>;
struct Context
{
    Ptr<Repository> repository;
    bool cache=false,profile=false;
    Profile metrics;
    std::map<int,Ids> ueIds,gnbIds;
    std::map<uint64_t,UeInfo> ueInfo;
    std::map<uint64_t,GnbInfo> gnbInfo;
    std::map<uint64_t,Reports> reports;
    std::map<uint64_t,double> demand;
    std::map<PositionKey,Positions> positions;
};
inline thread_local Context* active=nullptr;
class CycleScope
{
  public:
    explicit CycleScope(Ptr<Repository> repo): previous(active)
    {
        context.repository=repo;context.cache=enabled;context.profile=profiling;
        active=&context;
    }
    ~CycleScope(){lastProfile=std::move(context.metrics);active=previous;}
    CycleScope(const CycleScope&)=delete;
    CycleScope& operator=(const CycleScope&)=delete;
  private:
    Context context;
    Context* previous;
};
class OperationTimer
{
  public:
    explicit OperationTimer(const char* label):ctx(active),name(label)
    { if(ctx && ctx->profile)start=Clock::now(); }
    ~OperationTimer()
    {
        if(ctx && ctx->profile){auto& m=ctx->metrics[std::string("function:")+name];++m.requests;m.inclusiveUs+=std::chrono::duration<double,std::micro>(Clock::now()-start).count();}
    }
  private:
    Context* ctx;
    const char* name;
    Clock::time_point start;
};
class RepositoryView
{
  public:
    explicit RepositoryView(Ptr<Repository> repo):repository(repo){}
    const RepositoryView* operator->() const{return this;}
    Ids GetNrUeE2NodeIds() const {return Read("ue_ids",&Context::ueIds,0,[&]{return repository->GetNrUeE2NodeIds();});}
    Ids GetNrGnbE2NodeIds() const {return Read("gnb_ids",&Context::gnbIds,0,[&]{return repository->GetNrGnbE2NodeIds();});}
    UeInfo GetNrUeCellInfo(uint64_t id) const{return Read("ue_info",&Context::ueInfo,id,[&]{return repository->GetNrUeCellInfo(id);});}
    GnbInfo GetNrGnbCellInfo(uint64_t id) const{return Read("gnb_info",&Context::gnbInfo,id,[&]{return repository->GetNrGnbCellInfo(id);});}
    Reports GetNrUeRsrpRsrq(uint64_t id) const{return Read("rsrp",&Context::reports,id,[&]{return repository->GetNrUeRsrpRsrq(id);});}
    double GetNrUeAppDemand(uint64_t id) const{return Read("demand",&Context::demand,id,[&]{return repository->GetNrUeAppDemand(id);});}
    Positions GetNodePositions(uint64_t id,Time from,Time to,uint64_t limit) const
    {return Read("positions",&Context::positions,PositionKey{id,from.GetTimeStep(),to.GetTimeStep(),limit},[&]{return repository->GetNodePositions(id,from,to,limit);});}
  private:
    Ptr<Repository> repository;
    template<class K,class V,class Load>
    V Read(const char* label,std::map<K,V> Context::* member,const K& key,Load load) const
    {
        auto* c=active;
        if(!c || c->repository!=repository)return load();
        Metric* metric=c->profile?&c->metrics[label]:nullptr;
        if(metric)++metric->requests;
        auto& store=c->*member;
        if(c->cache)
        {
            auto found=store.find(key);
            if(found!=store.end()){if(metric)++metric->hits;return found->second;}
        }
        auto begin=metric?Clock::now():Clock::time_point{};
        V value=load();
        if(metric){++metric->misses;metric->rawUs+=std::chrono::duration<double,std::micro>(Clock::now()-begin).count();}
        if(c->cache)store.emplace(key,value);
        return value;
    }
};
inline void WriteProfile(std::ostream& out,uint64_t cycle)
{
    for(const auto& [name,m]:lastProfile)out<<cycle<<","<<name<<","<<m.requests<<","<<m.misses<<","<<m.hits<<","<<m.rawUs<<","<<m.inclusiveUs<<"\n";
}
}
