#include "ns3/core-module.h"
#include "ns3/oran-module.h"
#include "ns3/oran-scalar-compatibility.h"
#include "ns3/oran-nr-cell-control-state.h"
#include "grasp-benchmark-timing.h"
#include "grasp-cycle-repository.h"
#include <sqlite3.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <thread>
#include <numeric>
#include <unistd.h>
using namespace ns3;
using Clock=std::chrono::steady_clock;
struct NullBuffer:std::streambuf { int overflow(int c) override { return traits_type::not_eof(c); } std::streamsize xsputn(const char*,std::streamsize n) override{return n;} };
static NullBuffer nullBuffer;
static std::streambuf* originalCout=nullptr;
static double Micros(Clock::time_point t){return std::chrono::duration<double,std::micro>(Clock::now()-t).count();}
static std::string model="det",kind="controller",out="benchmark",models="";
static uint32_t cells=13,proposals=3,samples=10000,warmup=200,indexCycle=0;
static Ptr<OranNearRtRic> ric;
static Ptr<OranCmmConflictTriageNr> cmm;
static sqlite3* maintenance=nullptr;
static std::string dbPath;
static std::vector<uint64_t> gnbs,ues;
static std::vector<Vector> gnbPos,uePos;
static std::map<std::tuple<std::string,bool>,std::vector<Ptr<OranCommand>>> batch;
static std::ofstream csv;
static uint64_t checksum=0;
static bool snapshot=true,profile=false;
static std::ofstream profileCsv;
static void Sql(const std::string& q){char* error=nullptr;int rc=sqlite3_exec(maintenance,q.c_str(),nullptr,nullptr,&error);NS_ABORT_MSG_IF(rc!=SQLITE_OK,"Fixture SQL failed "<<q<<" "<<(error?error:""));sqlite3_free(error);}
static std::string Threads(){std::ifstream f("/proc/self/status");std::string line;while(std::getline(f,line))if(line.rfind("Threads:",0)==0)return line.substr(line.find_first_not_of(" \t",8));return "unknown";}
static void Metadata(){
 std::ofstream f(out+".metadata.json");
 f<<"{\n\"kind\":\""<<kind<<"\",\"predictor\":\""<<model<<"\",\"cells\":"<<cells<<",\"ues_per_cell\":4,\"proposals_per_cell\":"<<proposals<<",\"samples\":"<<samples<<",\"warmup\":"<<warmup<<",\"compiler\":\""<<__VERSION__<<"\",\"cplusplus\":"<<__cplusplus<<",\"onnxruntime\":\""<<OrtGetApiBase()->GetVersionString()<<"\",\"sqlite\":\""<<sqlite3_libversion()<<"\",\"hardware_concurrency\":"<<std::thread::hardware_concurrency()<<",\"os_threads_after_warmup\":\""<<Threads()<<"\",\"onnx_threading\":\"original default SessionOptions, no single-thread override\",\"repository\":\"original SQLite accessors; cache-ready tmpfs file; bounded latest telemetry\",\"checksum\":"<<checksum<<"}\n";
}
static void Progress(){std::ofstream f(out+".progress.json");f<<"{\"cycle\":"<<indexCycle<<",\"warmup\":"<<warmup<<",\"samples\":"<<samples<<",\"pid\":"<<getpid()<<"}\n";}
static void Cycle(){
 const auto now=Simulator::Now();
 // Snapshot ingestion and retention maintenance are outside the timed admission call.
 for(uint32_t c=0;c<cells;++c)ric->Data()->SavePosition(gnbs[c],gnbPos[c],now);
 for(uint32_t u=0;u<ues.size();++u){
  uint32_t c=u/4;uint16_t cell=c+1,rnti=u%4+1;
  double serving=-88.0+5.0*std::sin(.19*c+.11*indexCycle)-.25*(u%4);
  ric->Data()->SavePosition(ues[u],uePos[u],now);
  ric->Data()->SaveNrUeRsrpRsrq(ues[u],now,rnti,cell,serving,-10,true,0);
  ric->Data()->SaveNrUeRsrpRsrq(ues[u],now,rnti,(c+1)%cells+1,serving-25,-15,false,0);
 }
 Sql("DELETE FROM nodelocation WHERE simulationtime < "+std::to_string((now-Seconds(1.5)).GetTimeStep()));
 Sql("DELETE FROM nruersrprsrq WHERE simulationtime < "+std::to_string(now.GetTimeStep()));
 const auto begin=Clock::now();
 auto result=cmm->Filter(batch); // Includes the real by-value input copy and full controller path.
 const double total=Micros(begin);
 const auto timing=graspbench::last;
 if(profile && indexCycle>=warmup)graspcache::WriteProfile(profileCsv,indexCycle-warmup);
 NS_ABORT_MSG_IF(result.size()>cells,"More than one representative per cell");
 if(indexCycle>=warmup){
  NS_ABORT_MSG_IF(model!="det" && timing.inferenceCalls!=cells,"Learned calls bypassed or LSTM history incomplete");
  NS_ABORT_MSG_IF(total+1e-6<timing.s1Us+timing.s2Us,"Invalid nested timing boundaries");
  csv<<indexCycle-warmup<<","<<timing.s1Us<<","<<timing.s2Us<<","<<total<<","<<timing.historyUs<<","<<timing.inferenceUs<<","<<timing.inferenceCalls<<","<<result.size()<<"\n";
 }
 checksum+=result.size()+timing.inferenceCalls;
 // Event consumers are outside Filter in the normal architecture; drain to bound fixture state.
 for(auto id:gnbs){cmm->GetAndResetConflictEvents(id);cmm->GetAndResetIcpCounts(id);cmm->GetAndResetIcpActors(id);}
 ++indexCycle;
 if(indexCycle%100==0){csv.flush();Progress();}
 if(indexCycle<warmup+samples)Simulator::Schedule(Seconds(.5),&Cycle);
}
int main(int argc,char**argv){
 CommandLine cmd;cmd.AddValue("model","det|mlp|lstm",model);cmd.AddValue("kind","controller|kernel",kind);cmd.AddValue("cells","Cells",cells);cmd.AddValue("proposals","Instances per cell, multiple of three for controller",proposals);cmd.AddValue("samples","Measured cycles",samples);cmd.AddValue("warmup","Warm-up cycles",warmup);cmd.AddValue("out","Output prefix",out);cmd.AddValue("models","Frozen model directory",models);cmd.AddValue("snapshot","Per-Filter repository memoization",snapshot);cmd.AddValue("profile","Diagnostic query/function timings (not formal latency)",profile);cmd.Parse(argc,argv);
 graspcache::enabled=snapshot;graspcache::profiling=profile;
 if(profile){profileCsv.open(out+".profile.csv");profileCsv<<"cycle,operation,requests,misses,hits,raw_us,inclusive_us\n";}
 NS_ABORT_MSG_IF(cells<2||samples<1||proposals<1,"Invalid workload");
 csv.open(out+".csv");csv<<std::setprecision(12);
 if(kind=="kernel"){
  csv<<"cycle,stage1_kernel_us,checksum\n";
  std::vector<std::vector<OranScalarProposal>> inputs(cells);
  for(uint32_t c=0;c<cells;++c)for(uint32_t p=0;p<proposals;++p)inputs[c].push_back({40.0+(p%3==0?1:-1)+.05*(p%2),int(p%4),p%7});
  for(uint32_t i=0;i<warmup+samples;++i){auto begin=Clock::now();for(const auto&v:inputs){auto selected=SelectOranScalarWindow(v,.25);checksum+=selected.retained+selected.representative+selected.incompatiblePairs;}auto us=Micros(begin);if(i>=warmup)csv<<i-warmup<<","<<us<<","<<checksum<<"\n";}
  Metadata();return 0;
 }
 NS_ABORT_MSG_IF(proposals%3!=0,"Controller stress repeats three registered writer roles");
 dbPath="/dev/shm/grasp-runtime-"+std::to_string(getpid())+".db";
 auto helper=CreateObject<OranHelper>();helper->SetDataRepository("ns3::OranDataRepositorySqlite","DatabaseFile",StringValue(dbPath));helper->SetDefaultLogicModule("ns3::OranLmNoop");helper->SetConflictMitigationModule("ns3::OranCmmNoop");ric=helper->CreateNearRtRic();ric->Data()->Activate();
 NS_ABORT_MSG_IF(sqlite3_open(dbPath.c_str(),&maintenance)!=SQLITE_OK,"Cannot open fixture maintenance connection");
 cmm=CreateObject<OranCmmConflictTriageNr>();cmm->SetAttribute("NearRtRic",PointerValue(ric));cmm->SetAttribute("Verbose",BooleanValue(false));cmm->SetAttribute("EnableScalarTxPowerStage1",BooleanValue(true));cmm->SetAttribute("Method",StringValue(model=="mlp"?"proactive-gate-learned":model=="lstm"?"proactive-gate-learned-lstm":"proactive-gate"));
 if(model=="mlp")cmm->SetKpiResponseRsrpOnnxPath(models+"/kpi_response_rsrp_nr.onnx");
 if(model=="lstm")cmm->SetKpiResponseRsrpLstmOnnxPath(models+"/kpi_response_rsrp_lstm_nr.onnx");
 cmm->SetTxPowerStateReader([](uint64_t){return 40.0;});
 for(uint32_t c=0;c<cells;++c){
  auto id=ric->Data()->RegisterNodeNrGnb(c+1,c+1);gnbs.push_back(id);gnbPos.emplace_back(500*(c%10),500*(c/10),25);ric->Data()->SavePosition(id,gnbPos.back(),Seconds(0));ApplyNrCellControlParameter(id,"TTT",.16,false);ApplyNrCellControlParameter(id,"HYS",3,false);ApplyNrCellControlParameter(id,"RET",1,false);
  for(uint32_t u=0;u<4;++u){auto ue=ric->Data()->RegisterNodeNrUe(1000+c*4+u,10000+c*4+u);ues.push_back(ue);uePos.emplace_back(gnbPos.back().x+20+u,gnbPos.back().y+20,1.5);ric->Data()->SaveNrUeCellInfo(ue,c+1,u+1,Seconds(0));ric->Data()->SaveNrUeAppDemand(ue,Seconds(0),1+.1*u);ric->Data()->SavePosition(ue,uePos.back(),Seconds(0));}
  for(uint32_t k=0;k<proposals/3;++k)for(const auto&role:std::vector<std::string>{"EnergySaving","InterferenceCoordination","CoverageCapacity"}){auto p=CreateObject<OranCommandNr2NrTxPower>();p->SetAttribute("TargetE2NodeId",UintegerValue(id));p->SetAttribute("PowerDeltaDb",DoubleValue(role=="CoverageCapacity"?1:-1));batch[{role,false}].push_back(p);}
 }
 batch[{"Handover",false}]={};batch[{"MobilityLoadBalancing",false}]={};
 cmm->Activate();graspbench::enabled=true;originalCout=std::cout.rdbuf(&nullBuffer);
 csv<<"cycle,stage1_us,stage2_us,total_us,history_us,inference_us,inference_calls,output_commands\n";
 Simulator::Schedule(Seconds(.5),&Cycle);Simulator::Run();std::cout.rdbuf(originalCout);graspbench::enabled=false;csv.flush();Progress();Metadata();
 ric->Data()->Deactivate();sqlite3_close(maintenance);Simulator::Destroy();std::filesystem::remove(dbPath);std::cout<<"Completed "<<model<<" cells="<<cells<<" proposals="<<proposals<<" measured="<<samples<<"\n";
}
