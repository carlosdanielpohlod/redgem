#include "app/scene_activation.hpp"

#include <utility>

#include "app/load_progress.hpp"
#include "app/scene_bodies.hpp"

namespace redgem {

SceneActivation::SceneActivation(std::string name, SceneDesc desc, std::unique_ptr<PhysicsWorld> physics,
                                 int generation, std::optional<NavSettings> navigation)
    : name_(std::move(name)),
      desc_(std::move(desc)),
      scene_(Scene::from_desc(desc_)),
      physics_(std::move(physics)),
      waiting_(scene_.alive_ids()),
      generation_(generation),
      navigation_(navigation) {}

bool SceneActivation::advance(const FrameBudget& budget, Presenter& presenter, std::size_t upload_bytes) {
  if (!bodies_ready(budget) || !navigation_ready(budget)) return false;
  if (!presenter.prepare_scene(desc_, generation_, upload_bytes, budget)) return false;
  // A presenter that draws the pictures has them on the graphics card by now.
  if (presenter.draws_pictures()) desc_.decoded_images = {};
  return true;
}

// (The frame the last bodies, or the last columns, took all of goes no further: the next one does.)
bool SceneActivation::bodies_ready(const FrameBudget& budget) {
  if (bodies_made()) return true;
  make_bodies(budget);
  return bodies_made() && !budget.spent();
}

bool SceneActivation::navigation_ready(const FrameBudget& budget) {
  if (navigation_baked()) return true;
  return bake_navigation(budget) && !budget.spent();
}

float SceneActivation::progress(const Presenter& presenter) const {
  using namespace load_progress;
  const float bodies = share_of(next_body_, waiting_.size());
  const float navigation = navigation_baked() ? kAll : kNone;
  const float upload = presenter.prepared_share(desc_, generation_);
  return kBodiesShare * bodies + kNavigationShare * navigation + kUploadShare * upload;
}

void SceneActivation::make_world() {
  while (!bodies_made()) make_next_body();
  if (!navigation_baked()) finish_navigation();
}

std::optional<NavGrid> SceneActivation::take_navigation(NavBakeReport& report) {
  report = report_;
  std::optional<NavGrid> grid = std::move(grid_);
  grid_.reset();
  return grid;
}

void SceneActivation::make_bodies(const FrameBudget& budget) {
  // One body each frame at least, however little time is left, so that the scene does get there.
  while (!bodies_made()) {
    make_next_body();
    if (budget.spent()) return;
  }
}

bool SceneActivation::bake_navigation(const FrameBudget& budget) {
  if (navigation_job().advance(budget)) finish_navigation();
  return navigation_baked();
}

NavBakeJob& SceneActivation::navigation_job() {
  if (navigation_job_) return *navigation_job_;
  physics_->optimize_broad_phase();  // the bake's many rays and overlaps search it
  navigation_job_ = std::make_unique<NavBakeJob>(*physics_, navigation_.value_or(NavSettings{}));  // (set: it bakes)
  return *navigation_job_;
}

void SceneActivation::finish_navigation() {
  grid_ = navigation_job().finish(report_);
  navigation_job_.reset();
  navigation_baked_ = true;
}

void SceneActivation::make_next_body() { bodies::create({scene_, desc_}, *physics_, waiting_[next_body_++]); }

}  // namespace redgem
