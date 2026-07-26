/* -*- Mode:C++; c-file-style:"gnu"; indent-tabs-mode:nil; -*- */
/*
 * Author: Abdul Wadud
 * Affiliation: University College Dublin, Ireland.
 */
#ifndef ORAN_CMM_CONFLICT_TRIAGE_NR_H
#define ORAN_CMM_CONFLICT_TRIAGE_NR_H

#include "oran-cmm.h"

#include "ns3/nstime.h"

// NOTE: unlike model/oran-lm-*-onnx-*.{h,cc} (only compiled when
// CMakeLists.txt's OnnxRuntime_FOUND check passes, see
// oran_onnxruntime_sources), this file is always compiled -- Method values
// other than "proactive-gate-learned" have no ONNX dependency at all. Taking
// the include unconditionally here means this file now hard-requires
// onnxruntime to build, which is true in this project's Docker image
// (Dockerfile.ns3 always installs it) but is a regression for any
// hypothetical build without OnnxRuntime_FOUND, which previously built this
// file fine. The correct fix is guarding the ONNX members/methods behind a
// CMakeLists.txt-defined macro (mirroring OnnxRuntime_FOUND) instead of
// taking the dependency unconditionally; not done here for time, flagging
// instead.
#include <onnxruntime_cxx_api.h>

#include <array>
#include <cstdint>
#include <deque>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ns3
{

/**
 * \brief NR gNB counterpart of OranCmmConflictTriage.
 *
 * Identical triage framework and CDC classification logic (see
 * oran-cmm-conflict-triage.h for the full design rationale) -- only the
 * bucketed command/data-repository types differ (Nr2Nr commands, Nr-named
 * data-repository accessors) since this scenario keeps LTE and NR as
 * separate example families rather than a mixed-RAT run.
 */
class OranCmmConflictTriageNr : public OranCmm
{
  public:
    static TypeId GetTypeId();
    OranCmmConflictTriageNr();
    ~OranCmmConflictTriageNr() override;

    /**
     * ONNX model path for the learned KPI-response RSRP predictor (see
     * workspace/ml/kpi_predictor/train_kpi_response.py). Empty (the
     * default) disables it -- Method="proactive-gate-learned" without a
     * path set falls back to the deterministic pRsrp term, same as
     * Method="proactive-gate".
     */
    void SetKpiResponseRsrpOnnxPath(const std::string& path);

    /**
     * ONNX model path for the LSTM counterpart of the KPI-response RSRP
     * predictor (see workspace/ml/kpi_predictor/train_kpi_response_lstm.py).
     * Empty (the default) disables it. Selected via
     * Method="proactive-gate-learned-lstm", independent of
     * SetKpiResponseRsrpOnnxPath's MLP path -- the two are mutually
     * exclusive gate instantiations, not combinable in one run.
     */
    void SetKpiResponseRsrpLstmOnnxPath(const std::string& path);

    std::vector<Ptr<OranCommand>> Filter(
        std::map<std::tuple<std::string, bool>, std::vector<Ptr<OranCommand>>> inputCommands)
        override;

    std::map<std::string, uint32_t> GetAndResetIcpCounts(uint64_t e2NodeId);

    std::map<std::string, std::set<std::string>> GetAndResetIcpActors(uint64_t e2NodeId);

    struct ConflictEventRecord
    {
        std::string icp;
        std::string type;
        std::vector<std::string> conflicting;
        std::vector<std::string> affected;
        std::string winner;
    };

    std::vector<ConflictEventRecord> GetAndResetConflictEvents(uint64_t e2NodeId);

  private:
    struct ConflictRecord
    {
        uint32_t persistenceCount = 0;
        uint32_t deferCount       = 0;
        uint32_t harmfulCount     = 0;
        uint32_t benignCount      = 0;
        double   lastSeverity     = 0;
    };

    struct FutureCellPrediction
    {
        bool valid = false;
        uint32_t servedUes = 0;
        double ueFraction = 0.0;
        double loadMbps = 0.0;
        double loadFraction = 0.0;
        double worstPredictedRsrpDbm = 0.0;
    };

    double ComputeSeverity(double negDelta, double posDelta) const;
    double ComputeTriageScore(const ConflictRecord& rec,
                              double severity,
                              double scopeFraction) const;
    double SelectQacmFraction(double severity, double rsrpMarginDb) const;
    double GetWorstServingRsrpForEnb(uint64_t e2NodeId) const;
    double GetNrDemandMbpsForGnb(uint64_t e2NodeId) const;
    double GetNrCellScopeFraction(uint64_t e2NodeId) const;
    uint32_t GetNrUeCountForEnb(uint64_t e2NodeId) const;

    /**
     * Learned counterpart to the deterministic pRsrp term inside
     * ComputeProactiveConflictLikelihood: runs m_kpiResponseRsrpSession on
     * the CMM-accessible state (see FEATURE ORDER note above
     * train_kpi_response.py's STATE_COLS -- must match exactly) plus the
     * proposed TxPower delta, returning predicted next-tick min RSRP (dBm).
     * TxPower-only for now (delta_cio_db/delta_ttt_ms/delta_ret_deg are
     * fixed at 0 in this call path) -- see that script's docstring for why
     * avg_sinr_db/cdr/hsr/tl/ee_bits_per_j/cell_throughput_mbps aren't
     * inputs yet (not present in OranDataRepository, example-file-local).
     */
    double RunKpiResponseRsrpModel(uint64_t e2NodeId, double proposedTxpDeltaDb) const;

    /**
     * LSTM counterpart of RunKpiResponseRsrpModel: same task (predict
     * next-tick min RSRP given a proposed TxPower delta), but conditioned on
     * a kRsrpHistoryWindow-cycle history of cell state instead of just the
     * current tick, via m_rsrpHistoryBuffer. Requires
     * UpdateRsrpHistoryBuffer() to have already been called this cycle
     * (done once at the top of Filter()) so the buffer reflects the current
     * tick's state, not a stale one.
     *
     * Input features deliberately exclude absolute txp_dbm (unlike the
     * offline model-comparison's SEQ_COLS) -- this class has no accessor for
     * a cell's absolute TxPower, only proposed deltas; see
     * train_kpi_response_lstm.py's docstring. The per-tick window uses
     * exactly STATE_COLS (the same 8 features RunKpiResponseRsrpModel
     * already reads), so no new OranDataRepository access is needed.
     */
    double RunKpiResponseLstmRsrpModel(uint64_t e2NodeId, double proposedTxpDeltaDb) const;

    /**
     * Pushes this cycle's STATE_COLS snapshot (same 8 features
     * RunKpiResponseRsrpModel reads) onto m_rsrpHistoryBuffer for every
     * known gNB, for RunKpiResponseLstmRsrpModel's history window. Called
     * once at the top of Filter(), guarded by m_lastHistoryUpdateTime so
     * repeated Filter() calls within the same cycle (if any) don't push
     * duplicate entries. Cells with fewer than kRsrpHistoryWindow samples
     * so far (early in the run) get the earliest available sample repeated
     * to pad the window, rather than special-casing a shorter window.
     */
    void UpdateRsrpHistoryBuffer();

    FutureCellPrediction PredictFutureCellState(uint64_t e2NodeId,
                                                double proposedDeltaDb) const;
    double ComputeNoisyOr(const std::vector<double>& evidence) const;
    double ComputeStructuralIcpEvidence(const std::string& icp,
                                        const std::string& issuingRole,
                                        const std::set<std::string>& activeRoles) const;
    double ComputeKpiEvidence(const std::string& icp,
                              const std::string& issuingRole,
                              const std::set<std::string>& activeRoles) const;
    double ComputeProactiveConflictLikelihood(uint64_t e2NodeId,
                                              const std::string& issuingRole,
                                              const std::string& icp,
                                              double proposedDeltaDb,
                                              const std::set<std::string>& activeRoles,
                                              std::vector<double>* evidenceOut) const;

    /**
     * Model-based, one-step-lookahead RL policy for Method="proactive-gate-rl":
     * queries RunKpiResponseRsrpModel twice -- once at the proposed delta
     * (the ALLOW hypothesis) and once at delta=0 (the SUPPRESS hypothesis,
     * i.e. what happens if this specific ES command is blocked) -- and
     * picks whichever action a reward function prefers, instead of
     * thresholding an abstract noisy-OR likelihood the way
     * ComputeProactiveConflictLikelihood does. reward(ALLOW) = m_rlEnergyValue
     * - m_rlPenaltyWeight * predicted_violation_depth_if_allowed;
     * reward(SUPPRESS) = -m_rlPenaltyWeight * predicted_violation_depth_if_suppressed.
     * m_rlEnergyValue is calibrated to the empirical mean incremental RSRP
     * cost of allowing vs suppressing across the harvested data (see
     * scratchpad/design_rl_reward.py from the 2026-07-19 session) -- an
     * expected-value-neutral operating point, not an arbitrary constant.
     * Falls back to the deterministic kinematic RSRP projection (same as
     * Method="proactive-gate") if no learned model is loaded.
     *
     * @param rewardAllowOut Optional: receives reward(ALLOW), for logging.
     * @param rewardSuppressOut Optional: receives reward(SUPPRESS), for logging.
     * @return true if the policy prefers SUPPRESS over ALLOW.
     */
    bool ComputeRlPolicyDecision(uint64_t e2NodeId,
                                 double proposedDeltaDb,
                                 double* rewardAllowOut,
                                 double* rewardSuppressOut) const;

    int LmPriority(const std::string& lmName) const;

    std::string LmToXappRole(const std::string& lmName) const;

    void EmitConflictEvent(uint64_t          enbE2Id,
                           const std::string& icp,
                           const std::string& type,
                           const std::vector<std::string>& conflicting,
                           const std::vector<std::string>& affected,
                           const std::string& winnerRole);

    /**
     * True if this gNB's worst serving RSRP is currently below the QoS
     * threshold, checked same-cycle. CDC only tags a Direct/Indirect
     * conflict when this is true -- structural param-issuer overlap alone
     * (e.g. a routine MLB CIO nudge with no other xApp under stress) is not
     * a conflict by itself. Same-cycle is empirically justified: a
     * dedicated large-amplitude TxPower step-response calibration (see
     * OranLmNr2NrTxpCalibration) showed RSRP responds same-cycle 98% of the
     * time (median lag 0). SINR does not show a same-cycle (or any
     * background-adjusted) signal, so SINR-based gating is deliberately not
     * implemented yet -- a known limitation, not an oversight.
     */
    bool IsRsrpKpiViolated(uint64_t e2NodeId) const;

    std::map<uint64_t, ConflictRecord> m_txpConflicts;
    std::map<uint64_t, std::map<std::string, uint32_t>> m_icpCounts;
    std::map<uint64_t, std::map<std::string, std::set<std::string>>> m_icpActors;
    std::map<uint64_t, std::vector<ConflictEventRecord>> m_conflictEvents;

    static constexpr double kRsrpQosThresholdDbm = -95.0;

    std::string m_method;
    double      m_tolerateThresh;
    double      m_deferThresh;
    uint32_t    m_deferMax;
    double      m_dampFraction;
    double      m_qacmZeta;
    double      m_wSeverity;
    double      m_wPersistence;
    double      m_wScope;
    double      m_proactiveRiskThreshold;
    double      m_proactiveRsrpGuardDb;
    double      m_proactiveCellCapacityMbps;
    uint32_t    m_predictionHorizonCycles;
    double      m_lmIntervalSec;
    double      m_positionLookbackSec;
    double      m_rsrpPathlossExponent;
    std::string m_conflictLogFile;
    std::ofstream m_logStream;

    double      m_rlEnergyValue;
    double      m_rlPenaltyWeight;

    bool m_kpiResponseRsrpEnabled = false;
    Ort::Env m_env;
    // mutable: Ort::Session::Run() isn't const (it has internal inference
    // engine/scratch-buffer state), but RunKpiResponseRsrpModel and
    // ComputeProactiveConflictLikelihood are logically pure computations and
    // stay const to match the rest of this class's evidence/scoring
    // functions -- same reasoning as any cache/engine-handle member.
    mutable Ort::Session m_kpiResponseRsrpSession{nullptr};
    Ort::MemoryInfo m_memoryInfo{Ort::MemoryInfo::CreateCpu(OrtDeviceAllocator, OrtMemTypeCPU)};
    Ort::AllocatorWithDefaultOptions m_allocator;

    bool m_kpiResponseLstmEnabled = false;
    mutable Ort::Session m_kpiResponseLstmSession{nullptr};

    // History window for RunKpiResponseLstmRsrpModel: kRsrpHistorySeqLen
    // features (STATE_COLS order: cio_db, ttt_ms, hys_db, ret_deg, n_ues,
    // min_rsrp_dbm, demand_mbps, capacity_mbps) per cycle, oldest-first, one
    // deque per gNB E2 node ID. Not mutable: only UpdateRsrpHistoryBuffer
    // (called non-const, from Filter()) writes it; RunKpiResponseLstmRsrpModel
    // only reads, staying const like RunKpiResponseRsrpModel.
    static constexpr std::size_t kRsrpHistoryWindow = 4;
    static constexpr std::size_t kRsrpHistorySeqLen = 8;
    std::map<uint64_t, std::deque<std::array<float, kRsrpHistorySeqLen>>> m_rsrpHistoryBuffer;
    Time m_lastHistoryUpdateTime = Time::Min();
};

} // namespace ns3

#endif // ORAN_CMM_CONFLICT_TRIAGE_NR_H
