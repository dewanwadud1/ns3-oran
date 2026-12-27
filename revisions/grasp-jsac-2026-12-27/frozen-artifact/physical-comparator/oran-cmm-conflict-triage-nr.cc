/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Author: Abdul Wadud
 * Affiliation: University College Dublin, Ireland.
 */
#include "oran-cmm-conflict-triage-nr.h"

#include "oran-command-nr-2-nr-cell-parameter.h"
#include "oran-command-nr-2-nr-handover.h"
#include "oran-command-nr-2-nr-tx-power.h"
#include "oran-command.h"
#include "oran-data-repository.h"
#include "oran-near-rt-ric.h"
#include "oran-nr-cell-control-state.h"
#include "oran-scalar-compatibility.h"

#include "ns3/abort.h"
#include "ns3/boolean.h"
#include "ns3/double.h"
#include "ns3/log.h"
#include "ns3/nstime.h"
#include "ns3/simulator.h"
#include "ns3/string.h"
#include "ns3/uinteger.h"
#include "ns3/vector.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("OranCmmConflictTriageNr");
NS_OBJECT_ENSURE_REGISTERED(OranCmmConflictTriageNr);

// ── CDC relationship tables (Algorithm 1 from Computer Networks manuscript) ──
static const std::map<std::string, std::set<std::string>> kP2X = {
    {"TxPower", {"ES", "MRO", "CCO", "MLB", "ICIC"}},
    {"CIO",     {"MRO", "MLB"}},
    {"TTT",     {"MRO", "MLB"}},
    {"RET",     {"CCO", "MLB"}},
};

static const std::map<std::string, std::vector<std::string>> kP2K = {
    {"TxPower", {"RSRP", "SINR", "Throughput", "EE", "CDR", "HSR"}},
    {"CIO",     {"CDR", "HSR", "TL", "RSRP-bias"}},
    {"TTT",     {"CDR", "HSR", "TL"}},
    {"RET",     {"RSRP", "SINR", "CDR", "HSR"}},
};

// A KPI can be protected by several independent xApps.
static const std::map<std::string, std::set<std::string>> kK2X = {
    {"EE", {"ES"}},
    {"SINR", {"CCO", "ICIC"}}, {"Throughput", {"CCO"}}, {"RSRP", {"CCO"}},
    {"CDR", {"MRO"}}, {"HSR", {"MRO"}}, {"CBR", {"MRO"}}, {"RSRP-bias", {"MRO"}},
    {"TL", {"MLB"}}, {"RUR", {"MLB"}},
};

// Direct pairs that can be resolved from commands already present in the
// current CMM batch. Stage 1 still verifies the target cell and opposing
// command directions at runtime. The registry alone never triggers a gate.
struct CriticalPairEntry
{
    std::string sourceXapp;
    std::string affectedXapp;
    std::string controlParameter;
    std::string conflictType;
};

static const std::vector<CriticalPairEntry> kCriticalPairRegistry = {
    {"ES", "CCO", "TxPower", "Direct"},
};

static bool
IsProactiveMethod(const std::string& method)
{
    return method == "proactive-gate" || method == "proactive-gate-learned" ||
           method == "proactive-gate-rl" || method == "proactive-gate-learned-lstm";
}

static bool
IsSupportedMethod(const std::string& method)
{
    return method == "noop" || method == "cancel" || method == "dampen" ||
           method == "priority" || method == "qacm" || method == "observe" ||
           method == "always-priority" || method == "confidence-triage" ||
           IsProactiveMethod(method);
}


static double
Distance2d(const Vector& a, const Vector& b)
{
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

TypeId
OranCmmConflictTriageNr::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::OranCmmConflictTriageNr")
            .SetParent<OranCmm>()
            .AddConstructor<OranCmmConflictTriageNr>()
            .AddAttribute("Method",
                          "Mitigation mechanism: cancel | dampen | priority | qacm | "
                          "observe | always-priority | confidence-triage | "
                          "proactive-gate | proactive-gate-learned | proactive-gate-rl | "
                          "proactive-gate-learned-lstm",
                          StringValue("priority"),
                          MakeStringAccessor(&OranCmmConflictTriageNr::m_method),
                          MakeStringChecker())
            .AddAttribute("RsrpQosThresholdDbm",
                          "Operator RSRP service floor used by confidence-triage and QACM.",
                          DoubleValue(-95.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_rsrpQosThresholdDbm),
                          MakeDoubleChecker<double>(-200.0, 0.0))
            .AddAttribute("TolerateThreshold",
                          "Triage score below which conflict is tolerated (all commands pass).",
                          DoubleValue(0.15),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_tolerateThresh),
                          MakeDoubleChecker<double>(0.0, 1.0))
            .AddAttribute("DeferThreshold",
                          "Triage score below which conflict is deferred (if D_max not reached).",
                          DoubleValue(0.40),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_deferThresh),
                          MakeDoubleChecker<double>(0.0, 2.0))
            .AddAttribute("DeferMax",
                          "Maximum consecutive deferral cycles (D_max) before forced mitigation.",
                          UintegerValue(2),
                          MakeUintegerAccessor(&OranCmmConflictTriageNr::m_deferMax),
                          MakeUintegerChecker<uint32_t>(0))
            .AddAttribute("DampFraction",
                          "Fraction of the delta removed from lower-priority command (dampen).",
                          DoubleValue(0.5),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_dampFraction),
                          MakeDoubleChecker<double>(0.0, 1.0))
            .AddAttribute("QacmZeta",
                          "Scale for QACM weighted-distance objective.",
                          DoubleValue(100.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_qacmZeta),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("WeightSeverity",
                          "Triage score weight for conflict severity.",
                          DoubleValue(0.5),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_wSeverity),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("WeightPersistence",
                          "Triage score weight for conflict persistence.",
                          DoubleValue(0.3),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_wPersistence),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("WeightScope",
                          "Triage score weight for conflict scope (fraction of UEs affected).",
                          DoubleValue(0.2),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_wScope),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("PredictionErrorBoundDb",
                          "Held-out absolute-error quantile (dB) for the one-cycle "
                          "worst-user RSRP prediction used by confidence-triage.",
                          DoubleValue(2.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_predictionErrorBoundDb),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("ProactiveRiskThreshold",
                          "Noisy-OR conflict-risk score above which proactive-gate suppresses "
                          "a harmful ES TxPower reduction.",
                          DoubleValue(0.65),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_proactiveRiskThreshold),
                          MakeDoubleChecker<double>(0.0, 1.0))
            .AddAttribute("EnableCriticalPairFastPath",
                          "Enable same-cycle, same-cell ES--CCO TxPower command arbitration. "
                          "Disable only for an explicit score-only ablation.",
                          BooleanValue(true),
                          MakeBooleanAccessor(
                              &OranCmmConflictTriageNr::m_enableCriticalPairFastPath),
                          MakeBooleanChecker())
            .AddAttribute("PhysicalThresholdOnly",
                          "Isolated comparator: current RSRP plus delta cutoff, no forecast/load.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&OranCmmConflictTriageNr::m_physicalThresholdOnly),
                          MakeBooleanChecker())
            .AddAttribute("EnableStage2", "Enable KPI-risk screening after Stage 1.",
                          BooleanValue(true),
                          MakeBooleanAccessor(&OranCmmConflictTriageNr::m_enableStage2),
                          MakeBooleanChecker())
            .AddAttribute("EnableScalarTxPowerStage1",
                          "Use the paper's scalar compatibility-window Stage 1 for real "
                          "ES/CCO/ICIC TxPower proposals instead of the legacy pair fast path.",
                          BooleanValue(false),
                          MakeBooleanAccessor(&OranCmmConflictTriageNr::m_enableScalarTxPowerStage1),
                          MakeBooleanChecker())
            .AddAttribute("TxPowerCompatibilityDb",
                          "Maximum difference between compatible clamped TxPower set points.",
                          DoubleValue(0.25),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_txPowerCompatibilityDb),
                          MakeDoubleChecker<double>(0.0))
            .AddAttribute("FairnessHistoryCycles",
                          "History window for equal-priority Stage 1 tie breaking.",
                          UintegerValue(20),
                          MakeUintegerAccessor(&OranCmmConflictTriageNr::m_fairnessHistoryCycles),
                          MakeUintegerChecker<uint32_t>(1))
            .AddAttribute("CommandAuditLogFile",
                          "Input proposal and CMM output command counts, before/after filtering.",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetCommandAuditLogFile),
                          MakeStringChecker())
            .AddAttribute("Stage1LogFile",
                          "Per-proposal scalar Stage 1 decisions, including compatible withholding.",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetStage1LogFile),
                          MakeStringChecker())
            .AddAttribute("ProactiveRsrpGuardDb",
                          "RSRP guard band above the QoS floor used to turn predicted RSRP "
                          "margin into runtime-risk evidence.",
                          DoubleValue(10.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_proactiveRsrpGuardDb),
                          MakeDoubleChecker<double>(0.1))
            .AddAttribute("ProactiveCellCapacityMbps",
                          "Per-gNB capacity used to normalize demand/load evidence in the "
                          "proactive conflict prior.",
                          DoubleValue(50.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_proactiveCellCapacityMbps),
                          MakeDoubleChecker<double>(0.001))
            .AddAttribute("PredictionHorizonCycles",
                          "Number of LM cycles used for proactive trajectory/load/KPI lookahead.",
                          UintegerValue(1),
                          MakeUintegerAccessor(&OranCmmConflictTriageNr::m_predictionHorizonCycles),
                          MakeUintegerChecker<uint32_t>(1))
            .AddAttribute("LmIntervalSec",
                          "LM query interval in seconds; horizon time is "
                          "PredictionHorizonCycles * LmIntervalSec.",
                          DoubleValue(0.5),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_lmIntervalSec),
                          MakeDoubleChecker<double>(0.001))
            .AddAttribute("PositionLookbackSec",
                          "Recent position window used to estimate UE velocity for trajectory "
                          "prediction.",
                          DoubleValue(2.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_positionLookbackSec),
                          MakeDoubleChecker<double>(0.001))
            .AddAttribute("RsrpPathlossExponent",
                          "Distance-ratio path-loss exponent used to project future RSRP "
                          "from current measurements.",
                          DoubleValue(3.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_rsrpPathlossExponent),
                          MakeDoubleChecker<double>(1.0, 6.0))
            .AddAttribute("ConflictLogFile",
                          "Path to CDC CSV output file (empty = disabled). "
                          "Columns: time_s,enb_e2id,icp,type,conflicting,affected,winner.",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetConflictLogFile),
                          MakeStringChecker())
            .AddAttribute("GateDecisionLogFile",
                          "Path to the independent proactive gate-decision CSV "
                          "(empty = disabled).",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetGateDecisionLogFile),
                          MakeStringChecker())
            .AddAttribute("TriageDecisionLogFile",
                          "Path to the confidence-triage decision CSV (empty = disabled).",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetTriageDecisionLogFile),
                          MakeStringChecker())
            .AddAttribute("KpiResponseRsrpOnnxPath",
                          "Physics-guided ONNX base-RSRP predictor used by "
                          "Method=\"proactive-gate-learned\" and Method=\"proactive-gate-rl\" "
                          "(required by those methods). See "
                          "workspace/ml/kpi_predictor/train_kpi_response.py.",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetKpiResponseRsrpOnnxPath),
                          MakeStringChecker())
            .AddAttribute("KpiResponseRsrpLstmOnnxPath",
                          "ONNX path for the history-conditioned base-RSRP predictor used by "
                          "Method=\"proactive-gate-learned-lstm\" (required by that method). Mutually "
                          "exclusive with KpiResponseRsrpOnnxPath -- the two are separate gate "
                          "instantiations. See "
                          "workspace/ml/kpi_predictor/train_kpi_response_lstm.py.",
                          StringValue(""),
                          MakeStringAccessor(&OranCmmConflictTriageNr::SetKpiResponseRsrpLstmOnnxPath),
                          MakeStringChecker())
            .AddAttribute("RlEnergyValue",
                          "Method=\"proactive-gate-rl\" only: reward assigned to letting an ES "
                          "TxPower-decrease command through, in dB-equivalent units comparable "
                          "to predicted RSRP violation depth. Calibrate to the empirical mean "
                          "incremental RSRP cost of allowing vs suppressing across harvested "
                          "data for an expected-value-neutral operating point.",
                          DoubleValue(2.4),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_rlEnergyValue),
                          MakeDoubleChecker<double>())
            .AddAttribute("RlPenaltyWeight",
                          "Method=\"proactive-gate-rl\" only: cost per dB of predicted RSRP "
                          "violation depth (predicted RSRP below the QoS floor), in the same "
                          "reward units as RlEnergyValue.",
                          DoubleValue(1.0),
                          MakeDoubleAccessor(&OranCmmConflictTriageNr::m_rlPenaltyWeight),
                          MakeDoubleChecker<double>(0.0));
    return tid;
}

OranCmmConflictTriageNr::OranCmmConflictTriageNr()
    : OranCmm()
{
    NS_LOG_FUNCTION(this);
    m_name = "CmmConflictTriageNr";
}

OranCmmConflictTriageNr::~OranCmmConflictTriageNr()
{
    NS_LOG_FUNCTION(this);
}

void
OranCmmConflictTriageNr::Activate()
{
    ValidateConfiguration();
    OranCmm::Activate();
}

void
OranCmmConflictTriageNr::ValidateConfiguration() const
{
    NS_ABORT_MSG_IF(!IsSupportedMethod(m_method),
                    "Unsupported OranCmmConflictTriageNr Method=\"" << m_method << "\"");
    NS_ABORT_MSG_IF(m_kpiResponseRsrpEnabled && m_kpiResponseLstmEnabled,
                    "MLP and LSTM KPI-response models are mutually exclusive");
    NS_ABORT_MSG_IF((m_method == "proactive-gate-learned" ||
                     m_method == "proactive-gate-rl") &&
                        !m_kpiResponseRsrpEnabled,
                    "Method=\"" << m_method << "\" requires KpiResponseRsrpOnnxPath");
    NS_ABORT_MSG_IF(m_method == "proactive-gate-learned-lstm" &&
                        !m_kpiResponseLstmEnabled,
                    "Method=\"proactive-gate-learned-lstm\" requires "
                    "KpiResponseRsrpLstmOnnxPath");
    NS_ABORT_MSG_IF(m_kpiResponseRsrpEnabled &&
                        m_method != "proactive-gate-learned" &&
                        m_method != "proactive-gate-rl",
                    "KpiResponseRsrpOnnxPath was set but Method=\"" << m_method
                                                                    << "\" does not use it");
    NS_ABORT_MSG_IF(m_kpiResponseLstmEnabled &&
                        m_method != "proactive-gate-learned-lstm",
                    "KpiResponseRsrpLstmOnnxPath was set but Method=\"" << m_method
                                                                        << "\" does not use it");
    NS_ABORT_MSG_IF(!m_gateDecisionLogFile.empty() && !IsProactiveMethod(m_method),
                    "GateDecisionLogFile is valid only for a proactive method");
    NS_ABORT_MSG_IF(!m_stage1LogFile.empty() &&
                        (!IsProactiveMethod(m_method) || !m_enableScalarTxPowerStage1 ||
                         !m_enableCriticalPairFastPath),
                    "Stage1LogFile requires an enabled proactive scalar Stage 1");
    NS_ABORT_MSG_IF(!m_triageDecisionLogFile.empty() &&
                        m_method != "observe" && m_method != "always-priority" &&
                        m_method != "confidence-triage",
                    "TriageDecisionLogFile is valid only for observe, always-priority, "
                    "or confidence-triage");
}

void
OranCmmConflictTriageNr::SetConflictLogFile(const std::string& path)
{
    if (m_logStream.is_open())
        m_logStream.close();
    m_conflictLogFile = path;
    if (path.empty())
        return;

    m_logStream.open(path, std::ios::out | std::ios::trunc);
    NS_ABORT_MSG_IF(!m_logStream.is_open(), "Cannot open conflict CSV: " << path);
    m_logStream << "time_s,enb_e2id,icp,type,conflicting,affected,winner\n";
    m_logStream.flush();
    NS_ABORT_MSG_IF(!m_logStream.good(), "Cannot write conflict CSV header: " << path);
}

void
OranCmmConflictTriageNr::SetGateDecisionLogFile(const std::string& path)
{
    if (m_gateDecisionLogStream.is_open())
        m_gateDecisionLogStream.close();
    m_gateDecisionLogFile = path;
    if (path.empty())
        return;

    m_gateDecisionLogStream.open(path, std::ios::out | std::ios::trunc);
    NS_ABORT_MSG_IF(!m_gateDecisionLogStream.is_open(), "Cannot open gate-decision CSV: " << path);
    m_gateDecisionLogStream
        << "event_id,time_s,enb_e2id,path,decision,actual_same_cell_pair,"
           "source_xapp,affected_xapp,es_delta_db,cco_delta_db,risk_score,threshold,"
           "p_icp,p_kpi,p_severity,p_scope,p_rsrp,p_load,p_runtime,"
           "current_worst_rsrp_dbm,predicted_worst_rsrp_dbm,current_n_ues,future_n_ues,"
           "predictor,proposed_delta_db\n";
    m_gateDecisionLogStream.flush();
    NS_ABORT_MSG_IF(!m_gateDecisionLogStream.good(),
                    "Cannot write gate-decision CSV header: " << path);
}

void
OranCmmConflictTriageNr::SetTriageDecisionLogFile(const std::string& path)
{
    if (m_triageDecisionLogStream.is_open())
        m_triageDecisionLogStream.close();
    m_triageDecisionLogFile = path;
    if (path.empty())
        return;

    m_triageDecisionLogStream.open(path, std::ios::out | std::ios::trunc);
    NS_ABORT_MSG_IF(!m_triageDecisionLogStream.is_open(),
                    "Cannot open triage-decision CSV: " << path);
    m_triageDecisionLogStream
        << "event_id,time_s,enb_e2id,decision,current_worst_rsrp_dbm,"
           "predicted_worst_rsrp_dbm,error_bound_db,lower_rsrp_dbm,upper_rsrp_dbm,"
           "qos_floor_dbm,negative_delta_db,positive_delta_db,negative_scale,"
           "persistence_count,defer_count\n";
    m_triageDecisionLogStream.flush();
    NS_ABORT_MSG_IF(!m_triageDecisionLogStream.good(),
                    "Cannot write triage-decision CSV header: " << path);
}

void
OranCmmConflictTriageNr::LogTriageDecision(uint64_t e2NodeId,
                                            const std::string& decision,
                                            double currentWorstRsrpDbm,
                                            double predictedWorstRsrpDbm,
                                            double negativeDeltaDb,
                                            double positiveDeltaDb,
                                            double negativeScale,
                                            const ConflictRecord& record)
{
    if (!m_triageDecisionLogStream.is_open())
        return;

    const double lower = predictedWorstRsrpDbm - m_predictionErrorBoundDb;
    const double upper = predictedWorstRsrpDbm + m_predictionErrorBoundDb;
    m_triageDecisionLogStream << m_nextTriageEventId++ << ","
                              << Simulator::Now().GetSeconds() << "," << e2NodeId << ","
                              << decision << "," << currentWorstRsrpDbm << ","
                              << predictedWorstRsrpDbm << "," << m_predictionErrorBoundDb << ","
                              << lower << "," << upper << "," << m_rsrpQosThresholdDbm << ","
                              << negativeDeltaDb << "," << positiveDeltaDb << ","
                              << negativeScale << "," << record.persistenceCount << ","
                              << record.deferCount << "\n";
    m_triageDecisionLogStream.flush();
    NS_ABORT_MSG_IF(!m_triageDecisionLogStream.good(),
                    "Failed writing triage-decision CSV: " << m_triageDecisionLogFile);
}

void
OranCmmConflictTriageNr::LogGateDecision(uint64_t e2NodeId,
                                         const std::string& path,
                                         const std::string& decision,
                                         bool actualSameCellPair,
                                         const std::string& sourceXapp,
                                         const std::string& affectedXapp,
                                         double esDeltaDb,
                                         bool hasCcoDelta,
                                         double ccoDeltaDb,
                                         bool hasRiskEvidence,
                                         double riskScore,
                                         const ProactiveRiskEvidence& evidence)
{
    if (!m_gateDecisionLogStream.is_open())
        return;

    auto writeOptional = [this](bool present, double value) {
        if (present)
        {
            NS_ABORT_MSG_IF(!std::isfinite(value),
                            "Non-finite value passed to gate-decision logger");
            m_gateDecisionLogStream << value;
        }
    };

    m_gateDecisionLogStream << m_nextGateEventId++ << ","
                            << Simulator::Now().GetSeconds() << "," << e2NodeId << "," << path
                            << "," << decision << "," << (actualSameCellPair ? 1 : 0) << ","
                            << sourceXapp << "," << affectedXapp << ",";
    writeOptional(sourceXapp == "ES", esDeltaDb);
    m_gateDecisionLogStream << ",";
    writeOptional(hasCcoDelta, ccoDeltaDb);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, riskScore);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, m_proactiveRiskThreshold);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pIcp);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pKpi);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pSeverity);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pScope);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pRsrp);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pLoad);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.pRuntime);
    m_gateDecisionLogStream << ",";
    writeOptional(true, evidence.currentWorstRsrpDbm);
    m_gateDecisionLogStream << ",";
    writeOptional(hasRiskEvidence, evidence.predictedWorstRsrpDbm);
    m_gateDecisionLogStream << "," << evidence.currentUes << ",";
    if (hasRiskEvidence && evidence.futureValid)
        m_gateDecisionLogStream << evidence.futureUes;
    m_gateDecisionLogStream << "," << evidence.predictor << "," << esDeltaDb << "\n";
    m_gateDecisionLogStream.flush();
    NS_ABORT_MSG_IF(!m_gateDecisionLogStream.good(),
                    "Failed writing gate-decision CSV: " << m_gateDecisionLogFile);
}

std::map<std::string, uint32_t>
OranCmmConflictTriageNr::GetAndResetIcpCounts(uint64_t e2NodeId)
{
    auto it = m_icpCounts.find(e2NodeId);
    if (it == m_icpCounts.end())
    {
        return {};
    }
    std::map<std::string, uint32_t> counts = it->second;
    m_icpCounts.erase(it);
    return counts;
}

std::map<std::string, std::set<std::string>>
OranCmmConflictTriageNr::GetAndResetIcpActors(uint64_t e2NodeId)
{
    auto it = m_icpActors.find(e2NodeId);
    if (it == m_icpActors.end())
    {
        return {};
    }
    std::map<std::string, std::set<std::string>> actors = it->second;
    m_icpActors.erase(it);
    return actors;
}

std::vector<OranCmmConflictTriageNr::ConflictEventRecord>
OranCmmConflictTriageNr::GetAndResetConflictEvents(uint64_t e2NodeId)
{
    auto it = m_conflictEvents.find(e2NodeId);
    if (it == m_conflictEvents.end())
    {
        return {};
    }
    std::vector<ConflictEventRecord> events = it->second;
    m_conflictEvents.erase(it);
    return events;
}

// ── CDC helpers ───────────────────────────────────────────────────────────────
std::string
OranCmmConflictTriageNr::LmToXappRole(const std::string& lmName) const
{
    if (lmName.find("InterferenceCoordination") != std::string::npos) return "ICIC";
    if (lmName.find("EnergySaving")         != std::string::npos) return "ES";
    if (lmName.find("CoverageCapacity")      != std::string::npos) return "CCO";
    if (lmName.find("OnnxCco")               != std::string::npos) return "CCO";
    if (lmName.find("KpiPrediction")         != std::string::npos) return "CCO";  // legacy advisor
    if (lmName.find("RsrpHandover")          != std::string::npos) return "MRO";
    if (lmName.find("OnnxMro")               != std::string::npos) return "MRO";
    if (lmName.find("MobilityLoadBalancing") != std::string::npos) return "MLB";
    if (lmName.find("OnnxMlb")               != std::string::npos) return "MLB";
    return "Unknown";
}

void
OranCmmConflictTriageNr::EmitConflictEvent(uint64_t          enbE2Id,
                                            const std::string& icp,
                                            const std::string& type,
                                            const std::vector<std::string>& conflicting,
                                            const std::vector<std::string>& affected,
                                            const std::string& winnerRole)
{
    double now = Simulator::Now().GetSeconds();

    m_conflictEvents[enbE2Id].push_back(
        ConflictEventRecord{icp, type, conflicting, affected, winnerRole});

    std::ostringstream oss;
    oss << "[CDC] t=" << now << "s gNB=" << enbE2Id
        << " ICP=" << icp << " type=" << type << " conflicting=[";
    for (size_t i = 0; i < conflicting.size(); i++)
        oss << (i ? "," : "") << conflicting[i];
    oss << "]";
    if (!affected.empty())
    {
        oss << " affected=[";
        for (size_t i = 0; i < affected.size(); i++)
            oss << (i ? "," : "") << affected[i];
        oss << "]";
    }
    oss << " kpis=[";
    auto pit = kP2K.find(icp);
    if (pit != kP2K.end())
        for (size_t i = 0; i < pit->second.size(); i++)
            oss << (i ? "," : "") << pit->second[i];
    oss << "] winner=" << winnerRole;

    std::cout << oss.str() << "\n";
    NS_LOG_INFO(oss.str());
    LogLogicToStorage(oss.str());

    if (m_logStream.is_open())
    {
        std::ostringstream conflRow, affRow;
        for (size_t i = 0; i < conflicting.size(); i++)
            conflRow << (i ? "|" : "") << conflicting[i];
        for (size_t i = 0; i < affected.size(); i++)
            affRow << (i ? "|" : "") << affected[i];
        m_logStream << now << "," << enbE2Id << "," << icp << "," << type << ","
                    << conflRow.str() << "," << affRow.str() << "," << winnerRole << "\n";
        m_logStream.flush();
        NS_ABORT_MSG_IF(!m_logStream.good(),
                        "Failed writing conflict CSV: " << m_conflictLogFile);
    }
}

int
OranCmmConflictTriageNr::LmPriority(const std::string& lmName) const
{
    if (lmName.find("RsrpHandover") != std::string::npos)
        return 0; // MRO
    if (lmName.find("OnnxMro") != std::string::npos)
        return 0; // MRO (ONNX)
    if (lmName.find("CoverageCapacity") != std::string::npos)
        return 1; // CCO
    if (lmName.find("OnnxCco") != std::string::npos)
        return 1; // CCO (ONNX)
    if (lmName.find("KpiPrediction") != std::string::npos)
        return 1; // Legacy advisor, rejected by corrected proactive methods
    if (lmName.find("MobilityLoadBalancing") != std::string::npos)
        return 2; // MLB
    if (lmName.find("OnnxMlb") != std::string::npos)
        return 2; // MLB (ONNX)
    if (lmName.find("EnergySaving") != std::string::npos)
        return 3; // ES
    if (lmName.find("InterferenceCoordination") != std::string::npos)
        return 2; // ICIC: below coverage protection, above energy saving
    return 4; // unknown → lowest priority
}

double
OranCmmConflictTriageNr::ComputeSeverity(double negDelta, double posDelta) const
{
    return std::min(1.0, (std::abs(negDelta) + std::abs(posDelta)) / 10.0);
}

double
OranCmmConflictTriageNr::ComputeTriageScore(const ConflictRecord& rec,
                                            double severity,
                                            double scopeFraction) const
{
    double persistenceNorm = std::min(1.0, rec.persistenceCount / 10.0);
    return m_wSeverity * severity + m_wPersistence * persistenceNorm +
           m_wScope * std::min(1.0, scopeFraction);
}

double
OranCmmConflictTriageNr::GetWorstServingRsrpForEnb(uint64_t e2NodeId) const
{
    if (m_nearRtRic == nullptr)
        return m_rsrpQosThresholdDbm - 1.0;

    Ptr<OranDataRepository> data = m_nearRtRic->Data();
    bool foundCell = false;
    uint16_t cellId = 0;
    std::tie(foundCell, cellId) = data->GetNrGnbCellInfo(e2NodeId);
    if (!foundCell)
        return m_rsrpQosThresholdDbm - 1.0;

    double worstRsrp = 0.0;
    bool   hasRsrp   = false;
    for (auto ueId : data->GetNrUeE2NodeIds())
    {
        bool ufound = false; uint16_t ueCell = 0, ueRnti = 0;
        std::tie(ufound, ueCell, ueRnti) = data->GetNrUeCellInfo(ueId);
        if (!ufound || ueCell != cellId)
            continue;
        for (const auto& meas : data->GetNrUeRsrpRsrq(ueId))
        {
            uint16_t r = 0, c = 0; double rsrp = 0.0, rsrq = 0.0;
            bool serving = false; uint8_t ccid = 0;
            std::tie(r, c, rsrp, rsrq, serving, ccid) = meas;
            if (c != cellId) continue;
            if (!hasRsrp || rsrp < worstRsrp) { worstRsrp = rsrp; hasRsrp = true; }
        }
    }
    return hasRsrp ? worstRsrp : (m_rsrpQosThresholdDbm - 1.0);
}

bool
OranCmmConflictTriageNr::IsRsrpKpiViolated(uint64_t e2NodeId) const
{
    return GetWorstServingRsrpForEnb(e2NodeId) < m_rsrpQosThresholdDbm;
}

double
OranCmmConflictTriageNr::SelectQacmFraction(double /*severity*/, double rsrpMarginDb) const
{
    return std::max(0.0, std::min(1.0, rsrpMarginDb / 20.0));
}

double
OranCmmConflictTriageNr::SelectRobustNegativeScale(double currentWorstRsrpDbm,
                                                    double positiveDeltaDb,
                                                    double negativeDeltaDb) const
{
    if (negativeDeltaDb >= 0.0)
        return 1.0;

    // Maximise the common scale on harmful (negative) commands subject to
    // current RSRP + positive commands + scale * negative commands - q >= QoS.
    // This is the least-distorting feasible point in the one-dimensional
    // proportional-action class. If even the positive commands cannot provide
    // the robust margin, the constraint is infeasible in this action class.
    // scale=0 then prevents any further coverage reduction; it does not claim
    // to restore the service floor.
    const double numerator = currentWorstRsrpDbm + positiveDeltaDb -
                             m_predictionErrorBoundDb - m_rsrpQosThresholdDbm;
    const double scale = numerator / (-negativeDeltaDb);
    return std::max(0.0, std::min(1.0, scale));
}

double
OranCmmConflictTriageNr::GetNrDemandMbpsForGnb(uint64_t e2NodeId) const
{
    if (m_nearRtRic == nullptr)
        return 0.0;

    Ptr<OranDataRepository> data = m_nearRtRic->Data();
    bool foundCell = false;
    uint16_t cellId = 0;
    std::tie(foundCell, cellId) = data->GetNrGnbCellInfo(e2NodeId);
    if (!foundCell)
        return 0.0;

    double demandMbps = 0.0;
    for (auto ueId : data->GetNrUeE2NodeIds())
    {
        bool foundUe = false;
        uint16_t ueCell = 0;
        uint16_t ueRnti = 0;
        std::tie(foundUe, ueCell, ueRnti) = data->GetNrUeCellInfo(ueId);
        if (foundUe && ueCell == cellId)
            demandMbps += data->GetNrUeAppDemand(ueId);
    }
    return demandMbps;
}

double
OranCmmConflictTriageNr::GetNrCellScopeFraction(uint64_t e2NodeId) const
{
    if (m_nearRtRic == nullptr)
        return 0.0;

    Ptr<OranDataRepository> data = m_nearRtRic->Data();
    bool foundCell = false;
    uint16_t cellId = 0;
    std::tie(foundCell, cellId) = data->GetNrGnbCellInfo(e2NodeId);
    if (!foundCell)
        return 0.0;

    uint32_t totalUes = 0;
    uint32_t cellUes = 0;
    for (auto ueId : data->GetNrUeE2NodeIds())
    {
        bool foundUe = false;
        uint16_t ueCell = 0;
        uint16_t ueRnti = 0;
        std::tie(foundUe, ueCell, ueRnti) = data->GetNrUeCellInfo(ueId);
        if (!foundUe)
            continue;
        totalUes++;
        if (ueCell == cellId)
            cellUes++;
    }
    return totalUes > 0 ? static_cast<double>(cellUes) / totalUes : 0.0;
}

uint32_t
OranCmmConflictTriageNr::GetNrUeCountForEnb(uint64_t e2NodeId) const
{
    if (m_nearRtRic == nullptr)
        return 0;

    Ptr<OranDataRepository> data = m_nearRtRic->Data();
    bool foundCell = false;
    uint16_t cellId = 0;
    std::tie(foundCell, cellId) = data->GetNrGnbCellInfo(e2NodeId);
    if (!foundCell)
        return 0;

    uint32_t cellUes = 0;
    for (auto ueId : data->GetNrUeE2NodeIds())
    {
        bool foundUe = false;
        uint16_t ueCell = 0;
        uint16_t ueRnti = 0;
        std::tie(foundUe, ueCell, ueRnti) = data->GetNrUeCellInfo(ueId);
        if (foundUe && ueCell == cellId)
            cellUes++;
    }
    return cellUes;
}

OranCmmConflictTriageNr::FutureCellPrediction
OranCmmConflictTriageNr::PredictFutureCellState(uint64_t e2NodeId, double proposedDeltaDb) const
{
    FutureCellPrediction out;
    if (m_nearRtRic == nullptr)
        return out;

    Ptr<OranDataRepository> data = m_nearRtRic->Data();
    const Time now = Simulator::Now();
    const Time lookback = Seconds(m_positionLookbackSec);
    const double horizonSec =
        static_cast<double>(m_predictionHorizonCycles) * m_lmIntervalSec;

    std::map<uint16_t, uint64_t> cellToE2;
    std::map<uint64_t, Vector> gnbPos;
    for (auto gnbId : data->GetNrGnbE2NodeIds())
    {
        bool foundCell = false;
        uint16_t cellId = 0;
        std::tie(foundCell, cellId) = data->GetNrGnbCellInfo(gnbId);
        if (!foundCell)
            continue;

        auto posHist = data->GetNodePositions(gnbId, Seconds(0), now, 1);
        if (posHist.empty())
            continue;
        cellToE2[cellId] = gnbId;
        gnbPos[gnbId] = posHist.rbegin()->second;
    }

    bool foundTargetCell = false;
    uint16_t targetCellId = 0;
    std::tie(foundTargetCell, targetCellId) = data->GetNrGnbCellInfo(e2NodeId);
    if (!foundTargetCell || gnbPos.find(e2NodeId) == gnbPos.end())
        return out;

    uint32_t totalUes = 0;
    for (auto ueId : data->GetNrUeE2NodeIds())
    {
        const Time from = now.GetSeconds() > m_positionLookbackSec ? now - lookback : Seconds(0);
        auto uePosHist = data->GetNodePositions(ueId, from, now, 2);
        if (uePosHist.empty())
            continue;

        Vector currentPos = uePosHist.rbegin()->second;
        Vector velocity(0.0, 0.0, 0.0);
        if (uePosHist.size() >= 2)
        {
            auto latest = uePosHist.rbegin();
            auto prev = latest;
            ++prev;
            const double dt = (latest->first - prev->first).GetSeconds();
            if (dt > 1e-9)
            {
                velocity.x = (latest->second.x - prev->second.x) / dt;
                velocity.y = (latest->second.y - prev->second.y) / dt;
                velocity.z = (latest->second.z - prev->second.z) / dt;
            }
        }

        Vector futurePos(currentPos.x + velocity.x * horizonSec,
                         currentPos.y + velocity.y * horizonSec,
                         currentPos.z + velocity.z * horizonSec);

        std::vector<std::tuple<uint16_t, uint16_t, double, double, bool, uint8_t>> meas =
            data->GetNrUeRsrpRsrq(ueId);
        if (meas.empty())
            continue;

        totalUes++;

        double bestEffectiveRsrp = -std::numeric_limits<double>::infinity();
        double bestRawRsrp = -std::numeric_limits<double>::infinity();
        uint64_t bestE2 = 0;

        for (const auto& m : meas)
        {
            uint16_t rnti = 0;
            uint16_t cellId = 0;
            double rsrp = 0.0;
            double rsrq = 0.0;
            bool serving = false;
            uint8_t ccid = 0;
            std::tie(rnti, cellId, rsrp, rsrq, serving, ccid) = m;
            if (!std::isfinite(rsrp))
                continue;

            auto e2It = cellToE2.find(cellId);
            if (e2It == cellToE2.end())
                continue;
            uint64_t candidateE2 = e2It->second;
            auto posIt = gnbPos.find(candidateE2);
            if (posIt == gnbPos.end())
                continue;

            const double dNow = std::max(1.0, Distance2d(currentPos, posIt->second));
            const double dFuture = std::max(1.0, Distance2d(futurePos, posIt->second));
            double predictedRsrp =
                rsrp - 10.0 * m_rsrpPathlossExponent * std::log10(dFuture / dNow);
            if (candidateE2 == e2NodeId)
                predictedRsrp += proposedDeltaDb;

            const OranNrCellControlParams cp = GetNrCellControlParameters(candidateE2);
            const double effectiveRsrp = predictedRsrp + cp.cioDb;
            if (effectiveRsrp > bestEffectiveRsrp)
            {
                bestEffectiveRsrp = effectiveRsrp;
                bestRawRsrp = predictedRsrp;
                bestE2 = candidateE2;
            }
        }

        if (bestE2 == e2NodeId)
        {
            out.valid = true;
            out.servedUes++;
            out.loadMbps += data->GetNrUeAppDemand(ueId);
            if (out.servedUes == 1 || bestRawRsrp < out.worstPredictedRsrpDbm)
                out.worstPredictedRsrpDbm = bestRawRsrp;
        }
    }

    if (totalUes > 0)
    {
        out.valid = true;
        out.ueFraction = static_cast<double>(out.servedUes) / totalUes;
    }
    out.loadFraction = std::max(0.0, std::min(1.0, out.loadMbps / m_proactiveCellCapacityMbps));
    return out;
}

double
OranCmmConflictTriageNr::ComputeNoisyOr(const std::vector<double>& evidence) const
{
    double survival = 1.0;
    for (double p : evidence)
    {
        double bounded = std::max(0.0, std::min(1.0, p));
        survival *= (1.0 - bounded);
    }
    return 1.0 - survival;
}

double
OranCmmConflictTriageNr::ComputeStructuralIcpEvidence(
    const std::string& icp,
    const std::string& issuingRole,
    const std::set<std::string>& activeRoles) const
{
    auto it = kP2X.find(icp);
    if (it == kP2X.end())
        return 0.0;

    uint32_t competingActiveOwners = 0;
    uint32_t possibleCompetingOwners = 0;
    for (const auto& owner : it->second)
    {
        if (owner == issuingRole)
            continue;
        possibleCompetingOwners++;
        if (activeRoles.count(owner))
            competingActiveOwners++;
    }

    if (possibleCompetingOwners == 0)
        return 0.0;
    return static_cast<double>(competingActiveOwners) / possibleCompetingOwners;
}

double
OranCmmConflictTriageNr::ComputeKpiEvidence(const std::string& icp,
                                            const std::string& issuingRole,
                                            const std::set<std::string>& activeRoles) const
{
    auto it = kP2K.find(icp);
    if (it == kP2K.end() || it->second.empty())
        return 0.0;

    uint32_t affectedManagedKpis = 0;
    for (const auto& kpi : it->second)
    {
        auto xit = kK2X.find(kpi);
        if (xit == kK2X.end())
            continue;
        for (const auto& managingRole : xit->second)
            if (managingRole != issuingRole && activeRoles.count(managingRole))
            {
                affectedManagedKpis++;
                break; // Count each KPI once, even if it has several owners.
            }
    }
    return static_cast<double>(affectedManagedKpis) / it->second.size();
}

void
OranCmmConflictTriageNr::SetKpiResponseRsrpOnnxPath(const std::string& path)
{
    m_kpiResponseRsrpOnnxPath = path;
    if (path.empty())
        return;
    std::ifstream f(path.c_str());
    NS_ABORT_MSG_IF(!f.good(),
                    "KpiResponseRsrpOnnxPath \"" << path << "\" not found. Export it with "
                        << "workspace/ml/kpi_predictor/export_onnx.py.");
    m_kpiResponseRsrpSession = Ort::Session(m_env, path.c_str(), Ort::SessionOptions{});
    ValidateMlpSchema();
    m_kpiResponseRsrpEnabled = true;
}

void
OranCmmConflictTriageNr::ValidateMlpSchema() const
{
    NS_ABORT_MSG_IF(m_kpiResponseRsrpSession.GetInputCount() != 1,
                    "MLP ONNX must have exactly one input named state");
    NS_ABORT_MSG_IF(m_kpiResponseRsrpSession.GetOutputCount() != 1,
                    "MLP ONNX must have exactly one output named base_rsrp");

    const auto inputName =
        m_kpiResponseRsrpSession.GetInputNameAllocated(0UL, m_allocator);
    const auto outputName =
        m_kpiResponseRsrpSession.GetOutputNameAllocated(0UL, m_allocator);
    NS_ABORT_MSG_IF(std::string(inputName.get()) != "state",
                    "MLP ONNX input must be named state, found " << inputName.get());
    NS_ABORT_MSG_IF(std::string(outputName.get()) != "base_rsrp",
                    "MLP ONNX output must be named base_rsrp, found " << outputName.get());

    // TensorTypeAndShapeInfo is a non-owning view of TypeInfo in ORT 1.27.
    // Keep both owning TypeInfo objects alive until every type/shape check is
    // complete. Constructing the view from a temporary leaves it dangling.
    const auto inputTypeInfo = m_kpiResponseRsrpSession.GetInputTypeInfo(0);
    const auto outputTypeInfo = m_kpiResponseRsrpSession.GetOutputTypeInfo(0);
    const auto inputInfo = inputTypeInfo.GetTensorTypeAndShapeInfo();
    const auto outputInfo = outputTypeInfo.GetTensorTypeAndShapeInfo();
    const auto inputShape = inputInfo.GetShape();
    const auto outputShape = outputInfo.GetShape();
    NS_ABORT_MSG_IF(inputInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                    "MLP ONNX state input must be float32");
    NS_ABORT_MSG_IF(outputInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                    "MLP ONNX base_rsrp output must be float32");
    NS_ABORT_MSG_IF(inputShape.size() != 2 || inputShape[0] != 1 ||
                        inputShape[1] != 8,
                    "MLP ONNX state shape must be [1,8]");
    NS_ABORT_MSG_IF(outputShape.size() != 2 || outputShape[0] != 1 ||
                        outputShape[1] != 1,
                    "MLP ONNX base_rsrp shape must be [1,1]");

}

double
OranCmmConflictTriageNr::RunKpiResponseRsrpModel(uint64_t e2NodeId, double proposedTxpDeltaDb) const
{
    NS_ABORT_MSG_IF(!std::isfinite(proposedTxpDeltaDb),
                    "MLP gate received a non-finite TxPower candidate");
    NS_ABORT_MSG_IF(std::abs(proposedTxpDeltaDb) > 1.0 + 1e-9 ||
                        std::abs(proposedTxpDeltaDb - std::round(proposedTxpDeltaDb)) >
                            1e-9,
                    "MLP gate candidate " << proposedTxpDeltaDb
                                           << " dB is outside the validated {-1,0,+1} dB domain");

    // Exact physics-guided serving contract:
    // state = [cio_db, ttt_ms, hys_db, ret_deg, n_ues, min_rsrp_dbm,
    //          traffic_proxy_mbps, capacity_mbps].
    // The ONNX graph predicts the no-action next RSRP. The proposed TxPower
    // change is applied exactly once, below, in the dB domain.
    const OranNrCellControlParams cp = GetNrCellControlParameters(e2NodeId);
    const uint32_t currentUes = GetNrUeCountForEnb(e2NodeId);
    const double currentRsrp =
        currentUes == 0 ? kEmptyCellRsrpDbm : GetWorstServingRsrpForEnb(e2NodeId);
    std::vector<float> input{
        static_cast<float>(cp.cioDb),
        static_cast<float>(cp.tttSec * 1000.0),
        static_cast<float>(cp.hysDb),
        static_cast<float>(cp.retDeg),
        static_cast<float>(currentUes),
        static_cast<float>(currentRsrp),
        static_cast<float>(GetNrDemandMbpsForGnb(e2NodeId)),
        static_cast<float>(m_proactiveCellCapacityMbps),
    };

    std::array<int64_t, 2> shape{1, static_cast<int64_t>(input.size())};
    Ort::Value tensor = Ort::Value::CreateTensor<float>(
        m_memoryInfo, input.data(), input.size(), shape.data(), shape.size());
    std::array<const char*, 1> inputNames{"state"};
    std::array<const char*, 1> outputNames{"base_rsrp"};
    auto output = m_kpiResponseRsrpSession.Run(Ort::RunOptions{},
                                               inputNames.data(),
                                               &tensor,
                                               1,
                                               outputNames.data(),
                                               1);
    NS_ABORT_MSG_IF(output.size() != 1 || !output[0].IsTensor() ||
                        output[0].GetTensorTypeAndShapeInfo().GetElementCount() != 1,
                    "MLP ONNX returned an invalid base_rsrp tensor");
    const double baseRsrp = static_cast<double>(*output[0].GetTensorData<float>());
    const double predictedRsrp = baseRsrp + proposedTxpDeltaDb;
    NS_ABORT_MSG_IF(!std::isfinite(baseRsrp) || !std::isfinite(predictedRsrp),
                    "MLP ONNX returned a non-finite base/predicted RSRP");
    return predictedRsrp;
}

void
OranCmmConflictTriageNr::SetKpiResponseRsrpLstmOnnxPath(const std::string& path)
{
    m_kpiResponseLstmOnnxPath = path;
    if (path.empty())
        return;
    std::ifstream f(path.c_str());
    NS_ABORT_MSG_IF(!f.good(),
                    "KpiResponseRsrpLstmOnnxPath \"" << path << "\" not found. Export it with "
                        << "workspace/ml/kpi_predictor/export_lstm_onnx.py.");
    m_kpiResponseLstmSession = Ort::Session(m_env, path.c_str(), Ort::SessionOptions{});
    ValidateLstmSchema();
    m_kpiResponseLstmEnabled = true;
}

void
OranCmmConflictTriageNr::ValidateLstmSchema() const
{
    NS_ABORT_MSG_IF(m_kpiResponseLstmSession.GetInputCount() != 1,
                    "LSTM ONNX must have exactly one input named seq");
    NS_ABORT_MSG_IF(m_kpiResponseLstmSession.GetOutputCount() != 1,
                    "LSTM ONNX must have exactly one output named base_rsrp");

    const auto inputName =
        m_kpiResponseLstmSession.GetInputNameAllocated(0UL, m_allocator);
    const auto outputName =
        m_kpiResponseLstmSession.GetOutputNameAllocated(0UL, m_allocator);
    NS_ABORT_MSG_IF(std::string(inputName.get()) != "seq",
                    "LSTM ONNX input must be named seq, found " << inputName.get());
    NS_ABORT_MSG_IF(std::string(outputName.get()) != "base_rsrp",
                    "LSTM ONNX output must be named base_rsrp, found " << outputName.get());

    // Retain the owning TypeInfo objects while using their non-owning tensor
    // type/shape views. See ValidateMlpSchema().
    const auto inputTypeInfo = m_kpiResponseLstmSession.GetInputTypeInfo(0);
    const auto outputTypeInfo = m_kpiResponseLstmSession.GetOutputTypeInfo(0);
    const auto inputInfo = inputTypeInfo.GetTensorTypeAndShapeInfo();
    const auto outputInfo = outputTypeInfo.GetTensorTypeAndShapeInfo();
    const auto inputShape = inputInfo.GetShape();
    const auto outputShape = outputInfo.GetShape();
    NS_ABORT_MSG_IF(inputInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                    "LSTM ONNX seq input must be float32");
    NS_ABORT_MSG_IF(outputInfo.GetElementType() != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                    "LSTM ONNX base_rsrp output must be float32");
    NS_ABORT_MSG_IF(inputShape.size() != 3 || inputShape[0] != 1 ||
                        inputShape[1] != static_cast<int64_t>(kRsrpHistoryWindow) ||
                        inputShape[2] != static_cast<int64_t>(kRsrpHistorySeqLen),
                    "LSTM ONNX seq shape must be [1,4,8]");
    NS_ABORT_MSG_IF(outputShape.size() != 2 || outputShape[0] != 1 ||
                        outputShape[1] != 1,
                    "LSTM ONNX base_rsrp shape must be [1,1]");

}

void
OranCmmConflictTriageNr::UpdateRsrpHistoryBuffer()
{
    const Time now = Simulator::Now();
    if (now == m_lastHistoryUpdateTime)
        return; // already updated this cycle (Filter() can run more than once per tick)
    m_lastHistoryUpdateTime = now;

    if (m_nearRtRic == nullptr)
        return;
    Ptr<OranDataRepository> data = m_nearRtRic->Data();

    for (auto e2NodeId : data->GetNrGnbE2NodeIds())
    {
        // Same 8 features and same accessors as RunKpiResponseRsrpModel's
        // STATE_COLS -- deliberately no new OranDataRepository access.
        const OranNrCellControlParams cp = GetNrCellControlParameters(e2NodeId);
        const uint32_t currentUes = GetNrUeCountForEnb(e2NodeId);
        const double currentRsrp =
            currentUes == 0 ? kEmptyCellRsrpDbm : GetWorstServingRsrpForEnb(e2NodeId);
        std::array<float, kRsrpHistorySeqLen> snapshot{
            static_cast<float>(cp.cioDb),
            static_cast<float>(cp.tttSec * 1000.0),
            static_cast<float>(cp.hysDb),
            static_cast<float>(cp.retDeg),
            static_cast<float>(currentUes),
            static_cast<float>(currentRsrp),
            static_cast<float>(GetNrDemandMbpsForGnb(e2NodeId)),
            static_cast<float>(m_proactiveCellCapacityMbps),
        };

        auto& buf = m_rsrpHistoryBuffer[e2NodeId];
        buf.push_back(snapshot);
        while (buf.size() > kRsrpHistoryWindow)
            buf.pop_front();
    }
}

bool
OranCmmConflictTriageNr::HasFullRsrpHistory(uint64_t e2NodeId) const
{
    auto it = m_rsrpHistoryBuffer.find(e2NodeId);
    return it != m_rsrpHistoryBuffer.end() &&
           it->second.size() == kRsrpHistoryWindow;
}

double
OranCmmConflictTriageNr::RunKpiResponseLstmRsrpModel(uint64_t e2NodeId,
                                                     double proposedTxpDeltaDb) const
{
    NS_ABORT_MSG_IF(!std::isfinite(proposedTxpDeltaDb),
                    "LSTM gate received a non-finite TxPower candidate");
    NS_ABORT_MSG_IF(std::abs(proposedTxpDeltaDb) > 1.0 + 1e-9 ||
                        std::abs(proposedTxpDeltaDb - std::round(proposedTxpDeltaDb)) >
                            1e-9,
                    "LSTM gate candidate " << proposedTxpDeltaDb
                                            << " dB is outside the validated {-1,0,+1} dB domain");

    auto it = m_rsrpHistoryBuffer.find(e2NodeId);
    NS_ABORT_MSG_IF(it == m_rsrpHistoryBuffer.end() ||
                        it->second.size() != kRsrpHistoryWindow,
                    "RunKpiResponseLstmRsrpModel called for e2NodeId=" << e2NodeId
                        << " without four real history snapshots");
    const auto& buf = it->second;

    std::vector<float> seqData;
    seqData.reserve(kRsrpHistoryWindow * kRsrpHistorySeqLen);
    for (const auto& sample : buf)
        seqData.insert(seqData.end(), sample.begin(), sample.end());

    std::array<int64_t, 3> seqShape{1, static_cast<int64_t>(kRsrpHistoryWindow),
                                    static_cast<int64_t>(kRsrpHistorySeqLen)};
    Ort::Value inputTensor =
        Ort::Value::CreateTensor<float>(m_memoryInfo,
                                        seqData.data(),
                                        seqData.size(),
                                        seqShape.data(),
                                        seqShape.size());
    std::array<const char*, 1> inputNames{"seq"};
    std::array<const char*, 1> outputNames{"base_rsrp"};
    auto output = m_kpiResponseLstmSession.Run(Ort::RunOptions{},
                                               inputNames.data(),
                                               &inputTensor,
                                               1,
                                               outputNames.data(),
                                               1);
    NS_ABORT_MSG_IF(output.size() != 1 || !output[0].IsTensor() ||
                        output[0].GetTensorTypeAndShapeInfo().GetElementCount() != 1,
                    "LSTM ONNX returned an invalid base_rsrp tensor");
    const double baseRsrp = static_cast<double>(*output[0].GetTensorData<float>());
    const double predictedRsrp = baseRsrp + proposedTxpDeltaDb;
    NS_ABORT_MSG_IF(!std::isfinite(baseRsrp) || !std::isfinite(predictedRsrp),
                    "LSTM ONNX returned a non-finite base/predicted RSRP");
    return predictedRsrp;
}

bool
OranCmmConflictTriageNr::ComputeRlPolicyDecision(uint64_t e2NodeId,
                                                 double proposedDeltaDb,
                                                 double* rewardAllowOut,
                                                 double* rewardSuppressOut) const
{
    NS_ABORT_MSG_IF(!m_kpiResponseRsrpEnabled,
                    "RL gate reached inference without its required MLP model");
    const FutureCellPrediction futureAllow =
        PredictFutureCellState(e2NodeId, proposedDeltaDb);
    const FutureCellPrediction futureSuppress =
        PredictFutureCellState(e2NodeId, 0.0);
    const double safeEmptyRsrp =
        m_rsrpQosThresholdDbm + m_proactiveRsrpGuardDb;
    const double predictedRsrpAllow =
        futureAllow.valid && futureAllow.servedUes == 0
            ? safeEmptyRsrp
            : RunKpiResponseRsrpModel(e2NodeId, proposedDeltaDb);
    const double predictedRsrpSuppress =
        futureSuppress.valid && futureSuppress.servedUes == 0
            ? safeEmptyRsrp
            : RunKpiResponseRsrpModel(e2NodeId, 0.0);

    const double violationAllow = std::max(0.0, m_rsrpQosThresholdDbm - predictedRsrpAllow);
    const double violationSuppress = std::max(0.0, m_rsrpQosThresholdDbm - predictedRsrpSuppress);

    const double rewardAllow = m_rlEnergyValue - m_rlPenaltyWeight * violationAllow;
    const double rewardSuppress = 0.0 - m_rlPenaltyWeight * violationSuppress;

    if (rewardAllowOut != nullptr)
        *rewardAllowOut = rewardAllow;
    if (rewardSuppressOut != nullptr)
        *rewardSuppressOut = rewardSuppress;

    return rewardSuppress > rewardAllow;
}

double
OranCmmConflictTriageNr::ComputeProactiveRiskScore(
    uint64_t e2NodeId,
    const std::string& issuingRole,
    const std::string& icp,
    double proposedDeltaDb,
    const std::set<std::string>& activeRoles,
    ProactiveRiskEvidence* evidenceOut) const
{
    NS_ABORT_MSG_IF(!std::isfinite(proposedDeltaDb),
                    "Risk gate received a non-finite TxPower candidate");
    ProactiveRiskEvidence evidence;
    evidence.currentUes = GetNrUeCountForEnb(e2NodeId);
    evidence.currentWorstRsrpDbm =
        evidence.currentUes == 0 ? kEmptyCellRsrpDbm
                                 : GetWorstServingRsrpForEnb(e2NodeId);
    evidence.pIcp = ComputeStructuralIcpEvidence(icp, issuingRole, activeRoles);
    evidence.pKpi = ComputeKpiEvidence(icp, issuingRole, activeRoles);
    evidence.pSeverity =
        std::max(0.0, std::min(1.0, std::abs(proposedDeltaDb) / 10.0));

    FutureCellPrediction future = PredictFutureCellState(e2NodeId, proposedDeltaDb);
    evidence.futureValid = future.valid;
    evidence.futureUes = future.servedUes;
    evidence.pScope =
        future.valid ? future.ueFraction : GetNrCellScopeFraction(e2NodeId);

    evidence.predictedWorstRsrpDbm =
        m_rsrpQosThresholdDbm + m_proactiveRsrpGuardDb;
    if (future.valid)
    {
        if (future.servedUes > 0)
            evidence.predictedWorstRsrpDbm = future.worstPredictedRsrpDbm;
        else
            evidence.predictor = "deterministic-empty-future";
    }
    else
    {
        evidence.predictedWorstRsrpDbm =
            evidence.currentWorstRsrpDbm + proposedDeltaDb;
    }

    const bool emptyFuture = future.valid && future.servedUes == 0;
    if (!emptyFuture && m_method == "proactive-gate-learned" &&
        m_kpiResponseRsrpEnabled && icp == "TxPower")
    {
        evidence.predictedWorstRsrpDbm =
            RunKpiResponseRsrpModel(e2NodeId, proposedDeltaDb);
        evidence.predictor = "mlp";
        evidence.learnedModelUsed = true;
    }
    else if (!emptyFuture && m_method == "proactive-gate-learned-lstm" &&
             m_kpiResponseLstmEnabled && icp == "TxPower")
    {
        if (HasFullRsrpHistory(e2NodeId))
        {
            evidence.predictedWorstRsrpDbm =
                RunKpiResponseLstmRsrpModel(e2NodeId, proposedDeltaDb);
            evidence.predictor = "lstm";
            evidence.learnedModelUsed = true;
        }
        else
        {
            evidence.predictor = "deterministic-warmup";
            evidence.warmup = true;
        }
    }

    const double predictedMarginDb =
        evidence.predictedWorstRsrpDbm - m_rsrpQosThresholdDbm;
    evidence.pRsrp =
        std::max(0.0,
                 std::min(1.0,
                          1.0 - (predictedMarginDb / m_proactiveRsrpGuardDb)));
    evidence.pLoad =
        future.valid
            ? future.loadFraction
            : std::max(0.0,
                       std::min(1.0,
                                GetNrDemandMbpsForGnb(e2NodeId) /
                                    m_proactiveCellCapacityMbps));
    evidence.pRuntime = ComputeNoisyOr({evidence.pRsrp, evidence.pLoad});

    if (evidenceOut != nullptr)
        *evidenceOut = evidence;

    const double structuralPrior =
        ComputeNoisyOr({evidence.pIcp,
                        evidence.pKpi,
                        evidence.pSeverity,
                        evidence.pScope});
    const double riskScore = structuralPrior * evidence.pRuntime;
    NS_ABORT_MSG_IF(!std::isfinite(riskScore),
                    "Proactive risk computation produced a non-finite score");
    return riskScore;
}

void
OranCmmConflictTriageNr::SetCommandAuditLogFile(const std::string& path)
{
    if (m_commandAuditLogStream.is_open())
        m_commandAuditLogStream.close();
    m_commandAuditLogFile = path;
    if (path.empty())
        return;
    m_commandAuditLogStream.open(path);
    NS_ABORT_MSG_IF(!m_commandAuditLogStream.is_open(), "Cannot open command audit CSV: " << path);
    m_commandAuditLogStream << "batch_id,time_s,phase,proposal_id,source_xapp,enb_e2id,icp,value,is_delta\n";
    m_commandAuditLogStream.flush();
}

void
OranCmmConflictTriageNr::LogCommandAudit(const std::string& phase, uint64_t proposalId,
                                       const std::string& source, Ptr<OranCommand> command)
{
    if (!m_commandAuditLogStream.is_open())
        return;
    std::string icp = "Other";
    double value = 0.0;
    bool isDelta = false;
    if (auto txp = command->GetObject<OranCommandNr2NrTxPower>())
    {
        icp = "TxPower";
        value = txp->GetPowerDeltaDb();
        isDelta = true;
    }
    else if (auto cp = command->GetObject<OranCommandNr2NrCellParameter>())
    {
        icp = cp->GetParameterName();
        value = cp->GetValue();
        isDelta = cp->IsDelta();
    }
    else if (auto ho = command->GetObject<OranCommandNr2NrHandover>())
    {
        icp = "Handover";
        value = ho->GetTargetCellId();
    }
    m_commandAuditLogStream << m_auditBatchId << "," << Simulator::Now().GetSeconds()
        << "," << phase << "," << proposalId << "," << source
        << "," << command->GetTargetE2NodeId() << "," << icp
        << "," << value << "," << isDelta << "\n";
}

void
OranCmmConflictTriageNr::SetTxPowerStateReader(std::function<double(uint64_t)> reader)
{
    m_txPowerStateReader = std::move(reader);
}

void
OranCmmConflictTriageNr::SetStage1LogFile(const std::string& path)
{
    if (m_stage1LogStream.is_open())
        m_stage1LogStream.close();
    m_stage1LogFile = path;
    if (path.empty())
        return;
    m_stage1LogStream.open(path);
    NS_ABORT_MSG_IF(!m_stage1LogStream.is_open(), "Cannot open Stage 1 CSV: " << path);
    m_stage1LogStream << "time_s,enb_e2id,icp,source_xapp,requested_delta_db,"
                           "current_txp_dbm,effective_txp_dbm,priority,fairness,"
                           "proposals,incompatible_pairs,compatible_retained,decision\n";
    m_stage1LogStream.flush();
}

void
OranCmmConflictTriageNr::RecordScalarSuppression(uint64_t e2NodeId,
                                               const std::string& role)
{
    auto& history = m_scalarSuppressionHistory[{e2NodeId, role}];
    const auto now = Simulator::Now();
    if (history.empty() || history.back() != now)
        history.push_back(now);
}

void
OranCmmConflictTriageNr::ApplyScalarTxPowerStage1(
    std::map<std::tuple<std::string, bool>, std::vector<Ptr<OranCommand>>>& commands)
{
    NS_ABORT_MSG_IF(!m_txPowerStateReader, "Scalar Stage 1 requires an actual TxPower state reader");
    struct Proposal
    {
        Ptr<OranCommandNr2NrTxPower> command;
        std::string role;
        double requestedDelta;
        OranScalarProposal scalar;
    };
    std::map<uint64_t, std::vector<Proposal>> byNode;
    std::map<uint64_t, double> currentPower;
    const auto now = Simulator::Now();
    const auto cutoff = now - Seconds(m_fairnessHistoryCycles * m_lmIntervalSec);
    for (const auto& entry : commands)
    {
        const auto role = LmToXappRole(std::get<0>(entry.first));
        // Registered writers of this scalar adapter. Other parameters and
        // unregistered command types retain their existing routing.
        if (role != "ES" && role != "CCO" && role != "ICIC")
            continue;
        for (auto command : entry.second)
        {
            auto txp = command->GetObject<OranCommandNr2NrTxPower>();
            if (!txp)
                continue;
            const auto id = txp->GetTargetE2NodeId();
            if (!currentPower.count(id))
            {
                const double current = m_txPowerStateReader(id);
                NS_ABORT_MSG_IF(!std::isfinite(current) || current < 0.0 || current > 50.0,
                                "Invalid pre-command PHY TxPower for e2=" << id);
                currentPower[id] = current;
            }
            const double delta = txp->GetPowerDeltaDb();
            NS_ABORT_MSG_IF(!std::isfinite(delta), "Non-finite scalar TxPower proposal");
            auto& history = m_scalarSuppressionHistory[{id, role}];
            while (!history.empty() && history.front() < cutoff)
                history.pop_front();
            const uint64_t fairness = std::count_if(history.begin(), history.end(),
                                                   [now](Time t) { return t < now; });
            const double effective = std::max(0.0, std::min(50.0, currentPower.at(id) + delta));
            byNode[id].push_back({txp, role, delta,
                                 {effective, 4 - LmPriority(std::get<0>(entry.first)), fairness}});
        }
    }
    std::set<Ptr<OranCommand>> removed;
    for (const auto& item : byNode)
    {
        const auto id = item.first;
        const auto& proposals = item.second;
        std::vector<OranScalarProposal> scalar;
        for (const auto& p : proposals)
            scalar.push_back(p.scalar);
        const auto selection = SelectOranScalarWindow(scalar, m_txPowerCompatibilityDb);
        for (std::size_t i = 0; i < proposals.size(); ++i)
        {
            const auto& p = proposals[i];
            const char* decision = !selection.compatible[i] ? "SUPPRESS_INCOMPATIBLE" :
                (i == selection.representative ? "FORWARD_TO_STAGE2" : "COMPATIBLE_WITHHELD");
            if (i != selection.representative)
                removed.insert(p.command);
            else
                p.command->SetAttribute("PowerDeltaDb",
                    DoubleValue(p.scalar.effectiveValue - currentPower.at(id)));
            if (!selection.compatible[i])
                RecordScalarSuppression(id, p.role);
            if (m_stage1LogStream.is_open())
                m_stage1LogStream << now.GetSeconds() << "," << id << ",TxPower," << p.role
                    << "," << p.requestedDelta << "," << currentPower.at(id)
                    << "," << p.scalar.effectiveValue << "," << p.scalar.priority
                    << "," << p.scalar.fairness << "," << proposals.size()
                    << "," << selection.incompatiblePairs << "," << selection.retained
                    << "," << decision << "\n";
        }
        std::cout << "[GRAPH] t=" << now.GetSeconds() << " e2=" << id
                  << " icp=TxPower proposals=" << proposals.size()
                  << " edges=" << selection.incompatiblePairs
                  << " compatible_retained=" << selection.retained
                  << " representative=" << proposals[selection.representative].role << "\n";
    }
    if (m_stage1LogStream.is_open())
    {
        m_stage1LogStream.flush();
        NS_ABORT_MSG_IF(!m_stage1LogStream.good(), "Failed writing Stage 1 CSV");
    }
    for (auto& entry : commands)
    {
        auto& batch = entry.second;
        batch.erase(std::remove_if(batch.begin(), batch.end(),
                                  [&removed](Ptr<OranCommand> p) { return removed.count(p); }),
                    batch.end());
    }
}

// ── Main Filter ───────────────────────────────────────────────────────────────
std::vector<Ptr<OranCommand>>
OranCmmConflictTriageNr::Filter(
    std::map<std::tuple<std::string, bool>, std::vector<Ptr<OranCommand>>> inputCommands)
{
    NS_LOG_FUNCTION(this);
    NS_ABORT_MSG_IF(m_nearRtRic == nullptr,
                    "Attempting to run ConflictTriageNr CMM with NULL Near-RT RIC");

    ++m_auditBatchId;
    std::map<Ptr<OranCommand>, std::pair<uint64_t, std::string>> auditOrigins;
    if (m_commandAuditLogStream.is_open())
        for (const auto& entry : inputCommands)
            for (auto command : entry.second)
            {
                const auto role = LmToXappRole(std::get<0>(entry.first));
                const auto id = ++m_auditProposalId;
                auditOrigins[command] = {id, role};
                LogCommandAudit("PROPOSED", id, role, command);
            }

    if (m_method == "proactive-gate-learned-lstm")
        UpdateRsrpHistoryBuffer();

    std::set<std::string> availableRoles;
    for (const auto& entry : inputCommands)
        availableRoles.insert(LmToXappRole(std::get<0>(entry.first)));

    if (IsProactiveMethod(m_method))
    {
        for (const auto& entry : inputCommands)
        {
            NS_ABORT_MSG_IF(std::get<0>(entry.first).find("KpiPrediction") !=
                                std::string::npos,
                            "A KPI-prediction advisor LM was supplied to the corrected "
                            "proactive gate. Stage 1 accepts only real same-cell xApp "
                            "commands and the advisor must not be configured as an actuator.");
        }

        // Stage 1: identify an actual positive CCO TxPower command on the same
        // target and in this exact CMM batch. The registry does not trigger a
        // decision on its own.
        const CriticalPairEntry& criticalPair = kCriticalPairRegistry.front();
        std::map<uint64_t, double> actualCcoPositiveDeltaByNode;
        for (const auto& entry : inputCommands)
        {
            const std::string& lmName = std::get<0>(entry.first);
            if (LmToXappRole(lmName) != criticalPair.affectedXapp)
                continue;
            for (auto cmd : entry.second)
            {
                Ptr<OranCommandNr2NrTxPower> txp =
                    cmd->GetObject<OranCommandNr2NrTxPower>();
                if (!txp || txp->GetPowerDeltaDb() <= 0.0)
                    continue;
                NS_ABORT_MSG_IF(!std::isfinite(txp->GetPowerDeltaDb()),
                                "CCO issued a non-finite TxPower command");
                actualCcoPositiveDeltaByNode[txp->GetTargetE2NodeId()] +=
                    txp->GetPowerDeltaDb();
            }
        }

        uint32_t fastPathSuppressed = 0;
        if (m_enableCriticalPairFastPath && m_enableScalarTxPowerStage1)
            ApplyScalarTxPowerStage1(inputCommands);
        if (m_enableCriticalPairFastPath && !m_enableScalarTxPowerStage1)
        {
            for (auto& entry : inputCommands)
            {
                if (LmToXappRole(std::get<0>(entry.first)) != criticalPair.sourceXapp)
                    continue;
                auto& cmds = entry.second;
                cmds.erase(
                    std::remove_if(
                        cmds.begin(),
                        cmds.end(),
                        [this,
                         &actualCcoPositiveDeltaByNode,
                         &criticalPair,
                         &fastPathSuppressed](Ptr<OranCommand> cmd) {
                            Ptr<OranCommandNr2NrTxPower> txp =
                                cmd->GetObject<OranCommandNr2NrTxPower>();
                            if (!txp || txp->GetPowerDeltaDb() >= 0.0)
                                return false;

                            const uint64_t e2NodeId = txp->GetTargetE2NodeId();
                            auto ccoIt = actualCcoPositiveDeltaByNode.find(e2NodeId);
                            if (ccoIt == actualCcoPositiveDeltaByNode.end())
                                return false;
                            NS_ABORT_MSG_IF(!std::isfinite(txp->GetPowerDeltaDb()),
                                            "ES issued a non-finite TxPower command");

                            ProactiveRiskEvidence directEvidence;
                            directEvidence.currentUes = GetNrUeCountForEnb(e2NodeId);
                            directEvidence.currentWorstRsrpDbm =
                                directEvidence.currentUes == 0
                                    ? kEmptyCellRsrpDbm
                                    : GetWorstServingRsrpForEnb(e2NodeId);
                            directEvidence.predictor = "direct-pair";
                            LogGateDecision(e2NodeId,
                                            "direct-pair",
                                            "SUPPRESS",
                                            true,
                                            criticalPair.sourceXapp,
                                            criticalPair.affectedXapp,
                                            txp->GetPowerDeltaDb(),
                                            true,
                                            ccoIt->second,
                                            false,
                                            0.0,
                                            directEvidence);

                            std::ostringstream msg;
                            msg << "[GATE] t=" << Simulator::Now().GetSeconds()
                                << "s e2=" << e2NodeId
                                << " path=direct-pair pair="
                                << criticalPair.sourceXapp << "-"
                                << criticalPair.affectedXapp
                                << " icp=" << criticalPair.controlParameter
                                << " conflict_type=" << criticalPair.conflictType
                                << " es_delta_db=" << txp->GetPowerDeltaDb()
                                << " cco_delta_db=" << ccoIt->second
                                << " decision=SUPPRESS";
                            std::cout << msg.str() << "\n";
                            NS_LOG_INFO(msg.str());
                            LogLogicToStorage(msg.str());
                            fastPathSuppressed++;
                            return true;
                        }),
                    cmds.end());
            }
        }

        // Stage 2: the registered RSRP predictor screens surviving ES/ICIC reductions.
        uint32_t scoreSuppressed = 0;
        if (m_enableStage2)
        {
            for (auto& entry : inputCommands)
            {
                const std::string role = LmToXappRole(std::get<0>(entry.first));
                if (role != "ES" && role != "ICIC")
                    continue;

                auto& cmds = entry.second;
                cmds.erase(
                    std::remove_if(cmds.begin(),
                                   cmds.end(),
                                   [this, &availableRoles, &scoreSuppressed, role](Ptr<OranCommand> cmd) {
                                       Ptr<OranCommandNr2NrTxPower> txp =
                                           cmd->GetObject<OranCommandNr2NrTxPower>();
                                       if (!txp || txp->GetPowerDeltaDb() >= 0.0)
                                           return false;
                                       NS_ABORT_MSG_IF(!std::isfinite(txp->GetPowerDeltaDb()),
                                                       "ES issued a non-finite TxPower command");

                                       bool suppress;
                                       bool hasRiskEvidence = false;
                                       double riskScore = 0.0;
                                       ProactiveRiskEvidence evidence;
                                       std::ostringstream msg;
                                       msg << "[GATE] t=" << Simulator::Now().GetSeconds()
                                           << "s e2=" << txp->GetTargetE2NodeId()
                                           << " xapp=" << role
                                           << " icp=TxPower delta=" << txp->GetPowerDeltaDb();

                                       if (m_physicalThresholdOnly)
                                       {
                                           evidence.currentUes = GetNrUeCountForEnb(txp->GetTargetE2NodeId());
                                           evidence.futureUes = evidence.currentUes;
                                           evidence.currentWorstRsrpDbm = evidence.currentUes == 0
                                               ? kEmptyCellRsrpDbm
                                               : GetWorstServingRsrpForEnb(txp->GetTargetE2NodeId());
                                           evidence.predictedWorstRsrpDbm = evidence.currentWorstRsrpDbm
                                               + txp->GetPowerDeltaDb();
                                           evidence.predictor = "physical-threshold";
                                           // Empty current cells admit. Otherwise require finite current
                                           // evidence and projected RSRP >= the unchanged -95 dBm floor.
                                           suppress = evidence.currentUes > 0 &&
                                               (!std::isfinite(evidence.predictedWorstRsrpDbm) ||
                                                evidence.predictedWorstRsrpDbm < m_rsrpQosThresholdDbm);
                                           riskScore = suppress ? 1.0 : 0.0;
                                           evidence.pRsrp = riskScore;
                                           evidence.pRuntime = riskScore;
                                           hasRiskEvidence = true;
                                           msg << " path=physical-threshold current_rsrp="
                                               << evidence.currentWorstRsrpDbm
                                               << " projected_rsrp=" << evidence.predictedWorstRsrpDbm
                                               << " cutoff=" << m_rsrpQosThresholdDbm;
                                       }
                                       else if (m_method == "proactive-gate-rl" && role == "ES")
                                       {
                                           evidence.currentUes =
                                               GetNrUeCountForEnb(txp->GetTargetE2NodeId());
                                           evidence.currentWorstRsrpDbm =
                                               evidence.currentUes == 0
                                                   ? kEmptyCellRsrpDbm
                                                   : GetWorstServingRsrpForEnb(
                                                         txp->GetTargetE2NodeId());
                                           evidence.predictor = "mlp-rl";
                                           double rewardAllow = 0.0;
                                           double rewardSuppress = 0.0;
                                           suppress = ComputeRlPolicyDecision(txp->GetTargetE2NodeId(),
                                                                              txp->GetPowerDeltaDb(),
                                                                              &rewardAllow,
                                                                              &rewardSuppress);
                                           msg << " reward_allow=" << rewardAllow
                                               << " reward_suppress=" << rewardSuppress
                                               << " energy_value=" << m_rlEnergyValue
                                               << " penalty_weight=" << m_rlPenaltyWeight;
                                       }
                                       else
                                       {
                                           riskScore = ComputeProactiveRiskScore(
                                               txp->GetTargetE2NodeId(),
                                               role,
                                               "TxPower",
                                               txp->GetPowerDeltaDb(),
                                               availableRoles,
                                               &evidence);
                                           hasRiskEvidence = true;
                                           suppress = (riskScore >= m_proactiveRiskThreshold);
                                           msg << " path=score risk_score=" << riskScore
                                               << " evidence={icp=" << evidence.pIcp
                                               << ",kpi=" << evidence.pKpi
                                               << ",severity=" << evidence.pSeverity
                                               << ",scope=" << evidence.pScope
                                               << ",runtime=" << evidence.pRuntime << "}"
                                               << " threshold=" << m_proactiveRiskThreshold;
                                       }

                                       std::ostringstream affectedRoles;
                                       bool firstAffected = true;
                                       for (const auto& availableRole : availableRoles)
                                       {
                                           if (availableRole == role)
                                               continue;
                                           affectedRoles << (firstAffected ? "" : "|")
                                                         << availableRole;
                                           firstAffected = false;
                                       }
                                       LogGateDecision(txp->GetTargetE2NodeId(),
                                                       m_physicalThresholdOnly ? "physical-threshold" :
                                                       (m_method == "proactive-gate-rl" && role == "ES"
                                                           ? "rl-policy"
                                                           : "score"),
                                                       suppress ? "SUPPRESS" : "ALLOW",
                                                       false,
                                                       role,
                                                       affectedRoles.str(),
                                                       txp->GetPowerDeltaDb(),
                                                       false,
                                                       0.0,
                                                       hasRiskEvidence,
                                                       riskScore,
                                                       evidence);

                                       if (suppress)
                                       {
                                           msg << " decision=SUPPRESS";
                                           std::cout << msg.str() << "\n";
                                           NS_LOG_INFO(msg.str());
                                           LogLogicToStorage(msg.str());
                                           if (m_enableScalarTxPowerStage1)
                                               RecordScalarSuppression(txp->GetTargetE2NodeId(), role);
                                           scoreSuppressed++;
                                           return true;
                                       }

                                       msg << " decision=ALLOW";
                                       std::cout << msg.str() << "\n";
                                       NS_LOG_INFO(msg.str());
                                       LogLogicToStorage(msg.str());
                                       return false;
                                   }),
                    cmds.end());
            }
        }

        if (fastPathSuppressed > 0)
        {
            std::ostringstream gateMsg;
            gateMsg << "[GATE] t=" << Simulator::Now().GetSeconds()
                    << "s critical-pair fast path suppressed " << fastPathSuppressed
                    << " ES TXP- command(s) for "
                    << actualCcoPositiveDeltaByNode.size()
                    << " same-cell CCO target(s)";
            std::cout << gateMsg.str() << "\n";
            NS_LOG_INFO(gateMsg.str());
        }
        if (scoreSuppressed > 0)
        {
            std::ostringstream gateMsg;
            gateMsg << "[GATE] t=" << Simulator::Now().GetSeconds()
                    << "s risk-score gate suppressed " << scoreSuppressed
                    << " registered TXP- command(s)";
            std::cout << gateMsg.str() << "\n";
            NS_LOG_INFO(gateMsg.str());
        }
    }

    std::map<uint64_t, std::vector<std::pair<std::string, Ptr<OranCommandNr2NrTxPower>>>>
        txpByNode;

    std::map<std::pair<uint64_t, std::string>,
             std::vector<std::pair<std::string, Ptr<OranCommandNr2NrCellParameter>>>>
        cellParamByNodeAndParam;

    std::vector<Ptr<OranCommand>> passThrough;

    double nowCmdLog = Simulator::Now().GetSeconds();
    for (const auto& entry : inputCommands)
    {
        const std::string& lmName = std::get<0>(entry.first);
        const std::string  role   = LmToXappRole(lmName);
        for (auto cmd : entry.second)
        {
            uint64_t e2id = cmd->GetTargetE2NodeId();
            Ptr<OranCommandNr2NrTxPower> txp = cmd->GetObject<OranCommandNr2NrTxPower>();
            if (txp != nullptr)
            {
                std::cout << "[CMD] t=" << nowCmdLog << "s"
                          << " e2=" << e2id
                          << " xapp=" << role
                          << " icp=TxPower"
                          << " delta=" << std::showpos << txp->GetPowerDeltaDb()
                          << std::noshowpos << "\n";
                txpByNode[e2id].emplace_back(lmName, txp);
                m_icpCounts[e2id]["TxPower"]++;
                m_icpActors[e2id]["TxPower"].insert(role);
            }
            else
            {
                Ptr<OranCommandNr2NrCellParameter> cp =
                    cmd->GetObject<OranCommandNr2NrCellParameter>();
                if (cp != nullptr)
                {
                    std::cout << "[CMD] t=" << nowCmdLog << "s"
                              << " e2=" << e2id
                              << " xapp=" << role
                              << " icp=" << cp->GetParameterName()
                              << " value=" << cp->GetValue() << "\n";
                    auto key = std::make_pair(e2id, cp->GetParameterName());
                    cellParamByNodeAndParam[key].emplace_back(lmName, cp);
                    m_icpCounts[e2id][cp->GetParameterName()]++;
                    m_icpActors[e2id][cp->GetParameterName()].insert(role);
                }
                passThrough.push_back(cmd);
            }
        }
    }

    std::vector<Ptr<OranCommand>> result = passThrough;

    for (auto& nodeEntry : txpByNode)
    {
        uint64_t e2NodeId = nodeEntry.first;
        auto& cmds        = nodeEntry.second;

        if (cmds.size() <= 1)
        {
            for (auto& pr : cmds)
                result.push_back(pr.second);
            if (m_txpConflicts.count(e2NodeId))
            {
                m_txpConflicts[e2NodeId].persistenceCount = 0;
                m_txpConflicts[e2NodeId].deferCount       = 0;
            }
            continue;
        }

        std::set<std::string> txpRoles;
        for (auto& pr : cmds)
            txpRoles.insert(LmToXappRole(pr.first));
        if (txpRoles.size() <= 1)
        {
            for (auto& pr : cmds)
                result.push_back(pr.second);
            if (m_txpConflicts.count(e2NodeId))
            {
                m_txpConflicts[e2NodeId].persistenceCount = 0;
                m_txpConflicts[e2NodeId].deferCount       = 0;
            }
            continue;
        }

        double negSum = 0.0;
        double posSum = 0.0;
        for (auto& pr : cmds)
        {
            double d = pr.second->GetPowerDeltaDb();
            if (d < 0.0) negSum += d;
            else          posSum += d;
        }

        const bool confidencePolicy = m_method == "observe" ||
                                      m_method == "always-priority" ||
                                      m_method == "confidence-triage";
        const bool opposingCommands = negSum < -1e-9 && posSum > 1e-9;
        if (confidencePolicy && !opposingCommands)
        {
            // Multiple writers with the same direction are not a control
            // conflict. Preserve their commands and do not inflate the
            // persistence state used for actual opposing requests.
            for (auto& pr : cmds)
                result.push_back(pr.second);
            auto& alignedRec = m_txpConflicts[e2NodeId];
            alignedRec.persistenceCount = 0;
            alignedRec.deferCount = 0;
            const double currentRsrp = GetWorstServingRsrpForEnb(e2NodeId);
            LogTriageDecision(e2NodeId,
                              "ALIGNED_PASS",
                              currentRsrp,
                              currentRsrp + negSum + posSum,
                              negSum,
                              posSum,
                              1.0,
                              alignedRec);
            continue;
        }

        auto& rec = m_txpConflicts[e2NodeId];
        rec.persistenceCount++;
        double triageScore = 0.0;
        if (!confidencePolicy)
        {
            rec.lastSeverity = ComputeSeverity(negSum, posSum);
            triageScore = ComputeTriageScore(rec, rec.lastSeverity, 1.0);
        }

        // For the new policies, command opposition itself is the direct
        // conflict label.  A KPI violation is impact evidence, not a
        // prerequisite for detecting simultaneous writes to the same ICP.
        // Preserve the historical impact-gated logger for legacy policies.
        if ((confidencePolicy && opposingCommands) ||
            (!confidencePolicy && IsRsrpKpiViolated(e2NodeId)))
        {
            std::vector<std::string> conflictingRoles;
            int bestPriCdc = std::numeric_limits<int>::max();
            std::string winnerLmCdc;
            for (auto& pr : cmds)
            {
                conflictingRoles.push_back(LmToXappRole(pr.first));
                int pri = LmPriority(pr.first);
                if (pri < bestPriCdc) { bestPriCdc = pri; winnerLmCdc = pr.first; }
            }
            EmitConflictEvent(e2NodeId, "TxPower", "Direct",
                              conflictingRoles, {}, LmToXappRole(winnerLmCdc));
        }

        std::ostringstream msg;
        msg << "TXP conflict on e2=" << e2NodeId
            << " nCmds=" << cmds.size()
            << " negSum=" << negSum << " posSum=" << posSum
            << " persistence=" << rec.persistenceCount;
        if (!confidencePolicy)
        {
            msg << " severity=" << rec.lastSeverity
                << " score=" << triageScore;
        }

        auto keepHighestPriority = [&]() {
            int bestPri = std::numeric_limits<int>::max();
            Ptr<OranCommandNr2NrTxPower> bestCmd = nullptr;
            for (auto& pr : cmds)
            {
                const int pri = LmPriority(pr.first);
                if (pri < bestPri)
                {
                    bestPri = pri;
                    bestCmd = pr.second;
                }
            }
            if (bestCmd)
                result.push_back(bestCmd);
        };

        auto applyNegativeScale = [&](double scale) {
            for (auto& pr : cmds)
            {
                const double delta = pr.second->GetPowerDeltaDb();
                if (delta >= 0.0)
                {
                    result.push_back(pr.second);
                    continue;
                }
                const double scaledDelta = delta * scale;
                if (std::abs(scaledDelta) <= 1e-9)
                    continue;
                Ptr<OranCommandNr2NrTxPower> scaled =
                    CreateObject<OranCommandNr2NrTxPower>();
                scaled->SetAttribute("TargetE2NodeId", UintegerValue(e2NodeId));
                scaled->SetAttribute("PowerDeltaDb", DoubleValue(scaledDelta));
                result.push_back(scaled);
            }
        };

        if (confidencePolicy)
        {
            const double currentRsrp = GetWorstServingRsrpForEnb(e2NodeId);
            const double predictedRsrp = currentRsrp + negSum + posSum;
            const double lowerRsrp = predictedRsrp - m_predictionErrorBoundDb;
            const double upperRsrp = predictedRsrp + m_predictionErrorBoundDb;

            if (m_method == "observe")
            {
                rec.deferCount = 0;
                for (auto& pr : cmds)
                    result.push_back(pr.second);
                LogTriageDecision(e2NodeId,
                                  "OBSERVE_PASS",
                                  currentRsrp,
                                  predictedRsrp,
                                  negSum,
                                  posSum,
                                  1.0,
                                  rec);
            }
            else if (m_method == "always-priority")
            {
                rec.deferCount = 0;
                keepHighestPriority();
                LogTriageDecision(e2NodeId,
                                  "ALWAYS_PRIORITY",
                                  currentRsrp,
                                  predictedRsrp,
                                  negSum,
                                  posSum,
                                  0.0,
                                  rec);
            }
            else if (lowerRsrp >= m_rsrpQosThresholdDbm)
            {
                rec.benignCount++;
                rec.deferCount = 0;
                for (auto& pr : cmds)
                    result.push_back(pr.second);
                LogTriageDecision(e2NodeId,
                                  "TOLERATE",
                                  currentRsrp,
                                  predictedRsrp,
                                  negSum,
                                  posSum,
                                  1.0,
                                  rec);
            }
            else if (upperRsrp < m_rsrpQosThresholdDbm || rec.deferCount >= m_deferMax)
            {
                const bool forced = rec.deferCount >= m_deferMax &&
                                    upperRsrp >= m_rsrpQosThresholdDbm;
                const double negativeScale =
                    SelectRobustNegativeScale(currentRsrp, posSum, negSum);
                rec.harmfulCount++;
                rec.deferCount = 0;
                applyNegativeScale(negativeScale);
                LogTriageDecision(e2NodeId,
                                  forced ? "MITIGATE_AFTER_DEFER" : "MITIGATE",
                                  currentRsrp,
                                  predictedRsrp,
                                  negSum,
                                  posSum,
                                  negativeScale,
                                  rec);
            }
            else
            {
                // The empirical prediction interval crosses the QoS floor.
                // Hold only the harmful-direction commands for one more
                // observation while preserving coverage-improving commands.
                rec.deferCount++;
                applyNegativeScale(0.0);
                LogTriageDecision(e2NodeId,
                                  "DEFER",
                                  currentRsrp,
                                  predictedRsrp,
                                  negSum,
                                  posSum,
                                  0.0,
                                  rec);
            }
            continue;
        }

        if (m_method == "noop")
        {
            msg << " decision=NOOP(ES-wins)";
            LogLogicToStorage(msg.str());
            NS_LOG_INFO(msg.str());
            int worstPri = -1;
            Ptr<OranCommandNr2NrTxPower> esCmd = nullptr;
            for (auto& pr : cmds)
            {
                int pri = LmPriority(pr.first);
                if (pri > worstPri) { worstPri = pri; esCmd = pr.second; }
            }
            if (esCmd)
                result.push_back(esCmd);
        }
        else if (triageScore < m_tolerateThresh)
        {
            msg << " decision=TOLERATE";
            LogLogicToStorage(msg.str());
            NS_LOG_INFO(msg.str());
            rec.benignCount++;
            rec.deferCount = 0;
            for (auto& pr : cmds)
                result.push_back(pr.second);
        }
        else if (triageScore < m_deferThresh && rec.deferCount < m_deferMax)
        {
            msg << " decision=DEFER deferCount=" << rec.deferCount + 1;
            LogLogicToStorage(msg.str());
            NS_LOG_INFO(msg.str());
            rec.deferCount++;
            int bestPri = std::numeric_limits<int>::max();
            Ptr<OranCommandNr2NrTxPower> bestCmd = nullptr;
            for (auto& pr : cmds)
            {
                int pri = LmPriority(pr.first);
                if (pri < bestPri)
                {
                    bestPri = pri;
                    bestCmd = pr.second;
                }
            }
            if (bestCmd)
                result.push_back(bestCmd);
        }
        else
        {
            rec.harmfulCount++;
            rec.deferCount = 0;
            msg << " decision=MITIGATE method=" << m_method;
            LogLogicToStorage(msg.str());
            NS_LOG_INFO(msg.str());

            if (m_method == "cancel")
            {
                int bestPri = std::numeric_limits<int>::max();
                Ptr<OranCommandNr2NrTxPower> bestCmd = nullptr;
                std::string bestLm;
                for (auto& pr : cmds)
                {
                    int pri = LmPriority(pr.first);
                    if (pri < bestPri)
                    {
                        bestPri = pri;
                        bestCmd = pr.second;
                        bestLm  = pr.first;
                    }
                }
                if (bestCmd)
                {
                    NS_LOG_INFO("Triage cancel: keeping " << bestLm << " command, cancelling "
                                << (cmds.size() - 1) << " others.");
                    result.push_back(bestCmd);
                }
            }
            else if (m_method == "dampen")
            {
                int bestPri = std::numeric_limits<int>::max();
                for (auto& pr : cmds)
                    bestPri = std::min(bestPri, LmPriority(pr.first));

                for (auto& pr : cmds)
                {
                    int pri = LmPriority(pr.first);
                    if (pri == bestPri)
                    {
                        result.push_back(pr.second);
                    }
                    else
                    {
                        double scaledDelta = pr.second->GetPowerDeltaDb() * (1.0 - m_dampFraction);
                        if (std::abs(scaledDelta) > 1e-9)
                        {
                            Ptr<OranCommandNr2NrTxPower> dampened =
                                CreateObject<OranCommandNr2NrTxPower>();
                            dampened->SetAttribute("TargetE2NodeId",
                                                   UintegerValue(e2NodeId));
                            dampened->SetAttribute("PowerDeltaDb", DoubleValue(scaledDelta));
                            result.push_back(dampened);
                        }
                    }
                }
            }
            else if (m_method == "priority")
            {
                int bestPri = std::numeric_limits<int>::max();
                Ptr<OranCommandNr2NrTxPower> bestCmd = nullptr;
                for (auto& pr : cmds)
                {
                    int pri = LmPriority(pr.first);
                    if (pri < bestPri)
                    {
                        bestPri = pri;
                        bestCmd = pr.second;
                    }
                }
                if (bestCmd)
                    result.push_back(bestCmd);
            }
            else if (m_method == "qacm" || IsProactiveMethod(m_method))
            {
                double worstRsrp  = GetWorstServingRsrpForEnb(e2NodeId);
                double margin     = worstRsrp - m_rsrpQosThresholdDbm;
                double p          = SelectQacmFraction(rec.lastSeverity, margin);
                NS_LOG_INFO("Triage QACM: worstRsrp=" << worstRsrp
                            << " margin=" << margin << " p=" << p);
                for (auto& pr : cmds)
                {
                    double d = pr.second->GetPowerDeltaDb();
                    double scaledD = (d < 0.0) ? d * p : d * (1.0 - p);
                    if (std::abs(scaledD) > 1e-9)
                    {
                        Ptr<OranCommandNr2NrTxPower> scaled =
                            CreateObject<OranCommandNr2NrTxPower>();
                        scaled->SetAttribute("TargetE2NodeId", UintegerValue(e2NodeId));
                        scaled->SetAttribute("PowerDeltaDb", DoubleValue(scaledD));
                        result.push_back(scaled);
                    }
                }
            }
            else
            {
                NS_ABORT_MSG("Unsupported triage method reached arbitration: " << m_method);
            }
        }
    } // for each gNB

    for (auto& entry : cellParamByNodeAndParam)
    {
        uint64_t   nodeId    = entry.first.first;
        const std::string& paramName = entry.first.second;
        auto& pCmds = entry.second;

        if (kP2X.find(paramName) == kP2X.end())
            continue;

        std::set<std::string> issuingSet;
        for (auto& pr : pCmds)
            issuingSet.insert(LmToXappRole(pr.first));

        std::set<std::string> affectedRoles;

        auto kpit = kP2K.find(paramName);
        if (kpit != kP2K.end())
        {
            for (const auto& kpi : kpit->second)
            {
                auto kxit = kK2X.find(kpi);
                if (kxit == kK2X.end())
                    continue;
                for (const auto& managingRole : kxit->second)
                    if (!issuingSet.count(managingRole) && availableRoles.count(managingRole))
                        affectedRoles.insert(managingRole);
            }
        }

        std::vector<std::string> issuingVec(issuingSet.begin(), issuingSet.end());

        if (issuingSet.size() > 1)
        {
            if (IsRsrpKpiViolated(nodeId))
            {
                EmitConflictEvent(nodeId, paramName, "Direct", issuingVec, {}, issuingVec[0]);
            }
        }
        else
        {
            if (!affectedRoles.empty() && IsRsrpKpiViolated(nodeId))
            {
                std::vector<std::string> indVec(affectedRoles.begin(), affectedRoles.end());
                EmitConflictEvent(nodeId, paramName, "Indirect",
                                  issuingVec, indVec, issuingVec[0]);
            }
        }
    }

    if (m_commandAuditLogStream.is_open())
    {
        for (auto command : result)
        {
            auto origin = auditOrigins.find(command);
            LogCommandAudit("CMM_OUTPUT",
                            origin == auditOrigins.end() ? 0 : origin->second.first,
                            origin == auditOrigins.end() ? "CMM_DERIVED" : origin->second.second,
                            command);
        }
        m_commandAuditLogStream.flush();
        NS_ABORT_MSG_IF(!m_commandAuditLogStream.good(), "Failed writing command audit CSV");
    }
    return result;
}

} // namespace ns3
