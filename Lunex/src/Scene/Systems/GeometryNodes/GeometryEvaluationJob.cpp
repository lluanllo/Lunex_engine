#include "stpch.h"
#include "GeometryEvaluationJob.h"

#include "Core/JobSystem/JobSystem.h"
#include "Geometry/Evaluation/GeometryEvaluator.h"
#include "Nature/NatureGeometry.h"

#include <algorithm>

namespace Lunex {

	std::shared_ptr<GeometryEvaluationJob> GeometryEvaluationJob::Start(GeometryEvaluationInputs inputs, bool wait) {
		std::shared_ptr<GeometryEvaluationJob> job(new GeometryEvaluationJob(std::move(inputs)));
		if (wait || !JobSystem::IsInitialized()) job->Run();
		// The job holds itself alive until it ends, even when nobody waits for it any more
		else JobSystem::Get().Schedule([job] { job->Run(); }, nullptr, nullptr, JobPriority::Normal);
		return job;
	}

	void GeometryEvaluationJob::Run() {
		using namespace GeometryNodes;
		const GeometryEvaluationInputs& in = m_Inputs;
		Output& out = m_Output;

		EvaluationSettings settings;
		settings.Time = in.Time;
		// The first Geometry input receives the entity's mesh; the others take the entity's values
		bool geometryGiven = false;
		for (const Graph::InterfaceSocket& socket : in.Graph->GetInterfaceInputs()) {
			if (socket.Type == Graph::PinType::Geometry) {
				if (!geometryGiven && in.SourceGeometry) settings.Inputs[socket.Name].Geometry = *in.SourceGeometry;
				geometryGiven = true;
				continue;
			}
			const auto value = in.Values.find(socket.Name);
			const auto text = in.Texts.find(socket.Name);
			if (value == in.Values.end() && text == in.Texts.end()) continue;
			Graph::Pin pin;
			pin.Type = socket.Type;
			pin.DefaultValue = value != in.Values.end() ? value->second : socket.Default;
			if (text != in.Texts.end()) pin.StringValue = text->second;
			settings.Inputs[socket.Name] = DefaultValue(pin);
		}

		// Object Info: the mesh of another entity, its transform relative to this one
		const glm::mat4 selfInverse = glm::inverse(in.Self);
		const auto dependsOn = [&out](const std::string& name) {
			if (std::find(out.Dependencies.begin(), out.Dependencies.end(), name) == out.Dependencies.end()) out.Dependencies.push_back(name);
		};
		settings.ObjectGeometry = [&](const std::string& name, Geo::GeometrySet& geometry, glm::mat4& transform) {
			dependsOn(name);
			const auto it = in.Objects.find(name);
			if (it == in.Objects.end()) return false;   // not gathered: known now, read on the next run
			const GeometryObject& object = it->second;
			if (object.ReadsBack) {
				out.Errors.push_back({ 0, "'" + name + "' reads this entity too (dependency cycle)" });
				return false;
			}
			if (!object.Geometry) return false;
			geometry = *object.Geometry;
			transform = selfInverse * object.Transform;
			return true;
		};

		settings.ObjectTerrain = [&](const std::string& name, TerrainOfScene& terrain) {
			if (name.empty()) { terrain.Heights = in.Heights; return static_cast<bool>(in.Heights); }
			dependsOn(name);
			const auto it = in.Objects.find(name);
			if (it == in.Objects.end() || !it->second.Heights) return false;
			terrain.Heights = it->second.Heights;
			terrain.Transform = selfInverse * it->second.Transform;
			return true;
		};

		settings.Nature = [&](const std::string& recipe, int variation, float size, float detail, Geo::GeometrySet& geometry) {
			dependsOn(recipe);   // (made again when its file changes)
			const auto made = Nature::GeometryOf(recipe, variation, size, detail);
			if (made) geometry = *made;
			return static_cast<bool>(made);
		};

		EvaluationResult result = Evaluate(*in.Graph, settings);
		out.Model = Geo::ModelConversion::BuildModelData(result.Geometry);
		out.Emitters = Geo::RealizeEmitters(result.Geometry);
		out.UsesTime = result.UsesTime;
		for (const NodeMessage& m : result.Errors) out.Errors.push_back({ m.Node, m.Text });
		m_Done.store(true, std::memory_order_release);
	}

}
