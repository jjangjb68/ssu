# 메타데이터 검증 보고서

- 검증일: 2026-08-29
- 메타데이터 버전: 0.6.1
- YAML 스키마 버전: 3.1
- YAML SHA-256: `61f7d1fc3042444832da4a83e35ba40f1b8aed171952c56463bdde947295f708`
- 시나리오 카탈로그 SHA-256: `f194aa4dd0e35ffc36711ca7492287ae4702a79fb8591ac3b2cd98a061362b24`
- 설계요인 카탈로그 SHA-256: `d9f8e5047e604f9e4d5ae33f520e12a08c2bb598c49c97068797bd6701c5ce8a`
- 시뮬레이션 케이스 계획 SHA-256: `9f7cd79ff65f507904abf8cde83013da0807de505d3585b502dc74a03a201d39`

## 구조 검증

- YAML 필수 계약 검증: 통과
- 전체 시나리오 및 패밀리 수 검증: 통과
- 평가 마스터 시드와 보정 마스터 시드 분리: 통과
- 평가 반복 체크포인트: 50, 100, 150, 200, 250, 300
- 반복당 평가 실행 수: 104회(주 비교 95회 + ablation 6회 + activation 3회)
- 설계요인 카탈로그: `design_factor_catalog.csv`
- 시뮬레이션 케이스 계획: `simulation_case_plan.csv`
- 100회 반복 총 실행 수: 10,400회
- minimum_large_dataset_algorithm_runs: 10000
- activation 계약: `PARTIAL_ACTIVATION_STRESS`에서 `PARTIAL_RS`,
  `ABL_NO_PARTIAL`, `PROPOSED`를 동일 인스턴스로 비교
- activation 결과는 주 성능 집계에서 제외하고 구성요소 작동 증거로 별도 보고

검증 계약 표식:

```text
scenario_count_total: 26
scenario_count_full_algorithm_comparison: 19
scenario_count_ablation: 6
scenario_count_activation: 1
evaluation_runs_per_replication: 104
minimum_large_dataset_algorithm_runs: 10000
```

## v0.6.1 데이터셋 구조 보강

v0.6.1에서는 26개 시나리오 행을 단순 목록이 아니라 다변수 설계축의
수준 조합으로 명시하기 위해 `design_factor_catalog.csv`를 추가하였다.
또한 반복 수가 증가할 때 생성되는 시나리오 인스턴스와 알고리즘 실행 수를
`simulation_case_plan.csv`에 고정하였다.

핵심 해석은 다음과 같다.

- 26개 시나리오 조건은 고정된 운영조건 벡터이다.
- 반복 seed는 각 시나리오 조건을 독립 시뮬레이션 케이스로 확장한다.
- 적용 알고리즘과 ablation/activation 구성이 케이스별 결과 행을 만든다.
- 100회 반복부터 총 알고리즘 실행 수가 10,400회가 되어 1만회 이상 실험 데이터셋 조건을 만족한다.

## v0.6 변경 검증

- SLA 지연 직접삽입 승격 계약 반영
- 부분 재스케줄링 활성화 스트레스 생성 규칙 반영
- 무긴급장애 입력의 0 발생률 생성 지원
- 스트레스 생성은 최대 10개의 결정론적 하위 시드를 사용
- 수락조건: `PARTIAL_RS` 실행가능, 결과 유효, `used_partial_rescheduling=true`
- 정식 실행계획 수: 반복당 104회

기존 v0.5의 50회 보정 결과는 구현 변경 전 자료이므로 근거자료로 보존하되,
v0.6 최종평가 가중치 잠금에는 재사용하지 않는다.

## 상태 판정

메타데이터는 시나리오 정의, 구현 검증, v0.6 50회 가중치 재보정, v0.6.1
데이터셋 구조 보강을 마쳤으며 최종평가 실행을 시작할 수 있는 상태이다.

보정 결과 4개 보정 시나리오, 3개 프로파일, 각 50회 반복의 총 600개 실행이
모두 완료되었고 실행가능성 및 결과 유효성 검증을 통과하였다. 세 프로파일 모두
미처리 긴급장애와 자격조건 위반이 0건이므로 검토 가능하지만,
`RESPONSE_FOCUSED`가 전체 평균비용, SLA 준수율, 평균 응답시간에서 가장 우수하여
최종평가용 프로파일로 잠근다.

```yaml
weight_selection:
  current_profile: "RESPONSE_FOCUSED"
  selected_profile_after_calibration: "RESPONSE_FOCUSED"
  status: locked_for_evaluation

execution:
  experiment_phase: "evaluation"
```

- lifecycle_stage: `evaluation_ready`
- parameter_lock_state: `locked`
- CALIBRATION status: `complete`
- EVALUATION status: `ready_for_evaluation`
- weight_selection status: `locked_for_evaluation`

다음 단계는 평가 마스터 시드 `20260826`으로 50회 누적 평가 체크포인트를 생성하고,
이후 100·150·200·250·300회 체크포인트에서 수렴성을 점검하는 것이다.
