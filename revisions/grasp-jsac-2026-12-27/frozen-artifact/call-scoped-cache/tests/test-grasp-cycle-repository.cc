#include "ns3/core-module.h"
#include "ns3/oran-module.h"
#include "grasp-cycle-repository.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <unistd.h>
using namespace ns3;
int main()
{
    auto helper=CreateObject<OranHelper>();
    const std::string db="/dev/shm/grasp-cache-test-"+std::to_string(getpid())+".db";
    helper->SetDataRepository("ns3::OranDataRepositorySqlite","DatabaseFile",StringValue(db));
    helper->SetDefaultLogicModule("ns3::OranLmNoop");helper->SetConflictMitigationModule("ns3::OranCmmNoop");
    auto ric=helper->CreateNearRtRic();auto repo=ric->Data();repo->Activate();
    auto gnb=repo->RegisterNodeNrGnb(1,1);auto ue=repo->RegisterNodeNrUe(2,2);
    repo->SaveNrUeCellInfo(ue,1,1,Seconds(0));repo->SaveNrUeAppDemand(ue,Seconds(0),3.0);
    repo->SavePosition(ue,Vector(1,2,3),Seconds(0));repo->SavePosition(ue,Vector(4,5,6),Seconds(1));
    graspcache::RepositoryView view(repo);graspcache::enabled=true;graspcache::profiling=true;
    {
        graspcache::CycleScope cycle(repo);
        NS_ABORT_MSG_IF(view->GetNrUeAppDemand(ue)!=3.0,"Initial demand mismatch");
        NS_ABORT_MSG_IF(view->GetNrUeAppDemand(ue)!=3.0,"Repeated read mismatch");
        NS_ABORT_MSG_IF(view->GetNodePositions(ue,Seconds(0),Seconds(1),1).size()!=1,"Position limit=1");
        NS_ABORT_MSG_IF(view->GetNodePositions(ue,Seconds(0),Seconds(1),2).size()!=2,"Position limit in cache key");
        NS_ABORT_MSG_IF(view->GetNodePositions(ue,Seconds(1),Seconds(1),2).size()!=1,"Position range in cache key");
        NS_ABORT_MSG_IF(view->GetNodePositions(99999,Seconds(0),Seconds(1),2).size()!=0,"Missing node result");
    }
    NS_ABORT_MSG_IF(graspcache::lastProfile.at("demand").misses!=1||graspcache::lastProfile.at("demand").hits!=1,"Memoization did not occur");
    NS_ABORT_MSG_IF(graspcache::active!=nullptr,"Scope leaked");
    // Same Simulator::Now, but a newer repository report between calls: new scope
    // must refresh, not reuse a timestamp-keyed or process-lifetime snapshot.
    repo->SaveNrUeAppDemand(ue,Seconds(1),7.0);
    {
        graspcache::CycleScope cycle(repo);
        NS_ABORT_MSG_IF(view->GetNrUeAppDemand(ue)!=7.0,"Stale demand across same-time calls");
        auto outer=graspcache::active;
        {graspcache::CycleScope nested(repo);NS_ABORT_MSG_IF(view->GetNrUeAppDemand(ue)!=7.0,"Nested read");}
        NS_ABORT_MSG_IF(graspcache::active!=outer,"Nested scope did not restore outer context");
    }
    try{graspcache::CycleScope cycle(repo);throw std::runtime_error("scope cleanup test");}catch(const std::runtime_error&){}
    NS_ABORT_MSG_IF(graspcache::active!=nullptr,"Exception leaked active context");
    NS_ABORT_MSG_IF(view->GetNrUeAppDemand(ue)!=7.0,"Unscoped fallback mismatch");
    graspcache::enabled=false;
    {graspcache::CycleScope cycle(repo);view->GetNrUeAppDemand(ue);view->GetNrUeAppDemand(ue);}
    NS_ABORT_MSG_IF(graspcache::lastProfile.at("demand").misses!=2||graspcache::lastProfile.at("demand").hits!=0,"Reference switch did not bypass cache");
    repo->Deactivate();Simulator::Destroy();std::filesystem::remove(db);
    std::cout<<"PASS: full getter keys, missing state, per-call freshness, nested/exception cleanup, raw fallback and bypass\n";
}
