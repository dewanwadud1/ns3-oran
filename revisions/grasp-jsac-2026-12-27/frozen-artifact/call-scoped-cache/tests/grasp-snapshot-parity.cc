#include "ns3/core-module.h"
#include "ns3/oran-module.h"
#include "ns3/oran-nr-cell-control-state.h"
#include "grasp-cycle-repository.h"
#include "grasp-benchmark-timing.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <unistd.h>
using namespace ns3;
using Batch=std::map<std::tuple<std::string,bool>,std::vector<Ptr<OranCommand>>>;
static Ptr<OranNearRtRic> ric;
static Ptr<OranCmmConflictTriageNr> raw,cached;
static uint32_t cells=13,cycles=48,step=0;
static std::string model="det",models,out;
static std::vector<uint64_t> gnbs,ues;
static std::map<uint64_t,double> power;
static std::streambuf* originalCout;
struct NullBuffer:std::streambuf {int overflow(int c)override{return traits_type::not_eof(c);}std::streamsize xsputn(const char*,std::streamsize n)override{return n;}};
static NullBuffer nullBuffer;
static std::string Signature(const std::vector<Ptr<OranCommand>>& commands)
{
    std::ostringstream s;
    for(auto command:commands)
    {
        s<<command->GetInstanceTypeId().GetName()<<":"<<command->GetTargetE2NodeId()<<":";
        if(auto p=DynamicCast<OranCommandNr2NrTxPower>(command))s<<std::bit_cast<uint64_t>(p->GetPowerDeltaDb());
        else if(auto p=DynamicCast<OranCommandNr2NrCellParameter>(command))s<<p->GetParameterName()<<":"<<std::bit_cast<uint64_t>(p->GetValue())<<":"<<p->IsDelta();
        else s<<command->ToString();
        s<<"\n";
    }
    return s.str();
}
static Batch Commands()
{
    Batch batch;batch[{"RsrpHandover",false}]={};batch[{"MobilityLoadBalancing",false}]={};
    for(uint32_t c=0;c<cells;++c)
    {
        for(uint32_t role=0;role<3;++role)
        {
            if((c+step+role)%7==0)continue;
            auto p=CreateObject<OranCommandNr2NrTxPower>();p->SetAttribute("TargetE2NodeId",UintegerValue(gnbs[c]));p->SetAttribute("PowerDeltaDb",DoubleValue(role==2?1.0:-1.0));
            batch[{role==0?"EnergySaving":role==1?"InterferenceCoordination":"CoverageCapacity",false}].push_back(p);
        }
        if((step+c)%3==0)
        {
            auto p=CreateObject<OranCommandNr2NrCellParameter>();p->SetAttribute("TargetE2NodeId",UintegerValue(gnbs[c]));p->SetAttribute("ParameterName",StringValue("RET"));p->SetAttribute("Value",DoubleValue(1+(step+c)%3));batch[{"CoverageCapacity",false}].push_back(p);
        }
    }
    return batch;
}
static void Cycle()
{
    auto data=ric->Data();auto now=Simulator::Now();
    for(uint32_t c=0;c<cells;++c)
    {
        power[gnbs[c]]=((step+c)%11==0)?50.0:35.0+(step+c)%10;
        data->SavePosition(gnbs[c],Vector(400*c,0,25),now);
        ApplyNrCellControlParameter(gnbs[c],"CIO",double(int((step+c)%5)-2),false);
    }
    for(uint32_t u=0;u<ues.size();++u)
    {
        uint32_t c=u/4,serving=(c+((step/5)%2))%cells;
        data->SaveNrUeCellInfo(ues[u],serving+1,u%4+1,now);
        data->SavePosition(ues[u],Vector(400*c+20+.3*step,20+u%4,1.5),now);
        data->SaveNrUeAppDemand(ues[u],now,((u+step)%9==0)?0.0:1.0+.05*((u+step)%13));
        const double rsrp=-94+9*std::sin(.33*step+.17*u);
        data->SaveNrUeRsrpRsrq(ues[u],now,u%4+1,serving+1,rsrp,-10,true,0);
        data->SaveNrUeRsrpRsrq(ues[u],now,u%4+1,(serving+1)%cells+1,rsrp+(((step+u)%4==0)?3:-7),-15,false,0);
    }
    graspcache::enabled=false;auto a=raw->Filter(Commands());auto ta=graspbench::last;
    graspcache::enabled=true;auto b=cached->Filter(Commands());auto tb=graspbench::last;
    NS_ABORT_MSG_IF(Signature(a)!=Signature(b),"Command mismatch model="<<model<<" cells="<<cells<<" step="<<step);
    NS_ABORT_MSG_IF(ta.inferenceCalls!=tb.inferenceCalls,"Inference/fallback branch mismatch");
    for(auto id:gnbs)
    {
        NS_ABORT_MSG_IF(raw->GetAndResetIcpCounts(id)!=cached->GetAndResetIcpCounts(id),"Detector counts mismatch");
        NS_ABORT_MSG_IF(raw->GetAndResetIcpActors(id)!=cached->GetAndResetIcpActors(id),"Actors mismatch");
        auto x=raw->GetAndResetConflictEvents(id),y=cached->GetAndResetConflictEvents(id);NS_ABORT_MSG_IF(x.size()!=y.size(),"Conflict event count mismatch");
        for(size_t i=0;i<x.size();++i)NS_ABORT_MSG_IF(x[i].icp!=y[i].icp||x[i].type!=y[i].type||x[i].conflicting!=y[i].conflicting||x[i].affected!=y[i].affected||x[i].winner!=y[i].winner,"Conflict event mismatch");
    }
    if(++step<cycles)Simulator::Schedule(Seconds(.5),&Cycle);
}
int main(int argc,char**argv)
{
    CommandLine cmd;cmd.AddValue("model","det|mlp|lstm",model);cmd.AddValue("cells","Cells",cells);cmd.AddValue("cycles","Controlled cycles",cycles);cmd.AddValue("models","Frozen graphs",models);cmd.AddValue("out","Artifact prefix",out);cmd.Parse(argc,argv);
    auto db="/dev/shm/grasp-parity-"+std::to_string(getpid())+".db";
    auto helper=CreateObject<OranHelper>();helper->SetDataRepository("ns3::OranDataRepositorySqlite","DatabaseFile",StringValue(db));helper->SetDefaultLogicModule("ns3::OranLmNoop");helper->SetConflictMitigationModule("ns3::OranCmmNoop");ric=helper->CreateNearRtRic();ric->Data()->Activate();
    for(uint32_t c=0;c<cells;++c){gnbs.push_back(ric->Data()->RegisterNodeNrGnb(c+1,c+1));power[gnbs.back()]=35;for(uint32_t u=0;u<4;++u)ues.push_back(ric->Data()->RegisterNodeNrUe(1000+4*c+u,10000+4*c+u));}
    for(auto [isCached,ptr]:std::vector<std::pair<bool,Ptr<OranCmmConflictTriageNr>*>>{{false,&raw},{true,&cached}})
    {
        *ptr=CreateObject<OranCmmConflictTriageNr>();auto obj=*ptr;obj->SetAttribute("NearRtRic",PointerValue(ric));obj->SetAttribute("Verbose",BooleanValue(false));obj->SetAttribute("EnableScalarTxPowerStage1",BooleanValue(true));obj->SetAttribute("Method",StringValue(model=="mlp"?"proactive-gate-learned":model=="lstm"?"proactive-gate-learned-lstm":"proactive-gate"));
        if(model=="mlp")obj->SetKpiResponseRsrpOnnxPath(models+"/kpi_response_rsrp_nr.onnx");
        if(model=="lstm")obj->SetKpiResponseRsrpLstmOnnxPath(models+"/kpi_response_rsrp_lstm_nr.onnx");
        obj->SetTxPowerStateReader([](uint64_t id){return power.at(id);});
        obj->SetAttribute("GateDecisionLogFile",StringValue(out+(isCached?"-cached":"-raw")+"-gate.csv"));obj->SetAttribute("Stage1LogFile",StringValue(out+(isCached?"-cached":"-raw")+"-stage1.csv"));obj->Activate();
    }
    graspcache::profiling=false;graspbench::enabled=true;originalCout=std::cout.rdbuf(&nullBuffer);Simulator::Schedule(Seconds(.5),&Cycle);Simulator::Run();std::cout.rdbuf(originalCout);raw=nullptr;cached=nullptr;ric->Data()->Deactivate();Simulator::Destroy();std::filesystem::remove(db);
    std::cout<<"PASS controlled-input parity: "<<model<<" cells="<<cells<<" cycles="<<cycles<<"; bit-exact output commands, event/count/actor and inference-branch equality\n";
}
