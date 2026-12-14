#include "stpch.h"
#include "AnimYaml.h"

#include "Serialization/YamlMath.h"

#include <type_traits>

namespace Lunex::Anim::Yaml {

	namespace {
		// One field list per type, used by both the writer and the reader
		struct Writer {
			YAML::Emitter& Out;

			template<typename T>
			void operator()(const char* key, const T& v) {
				Out << YAML::Key << key << YAML::Value;
				if constexpr (std::is_enum_v<T>) Out << static_cast<int>(v);
				else if constexpr (std::is_same_v<T, uint8_t>) Out << static_cast<int>(v);
				else Out << v;
			}
			template<typename T, size_t N>
			void operator()(const char* key, const T (&v)[N]) {
				Out << YAML::Key << key << YAML::Value << YAML::Flow << YAML::BeginSeq;
				for (size_t i = 0; i < N; i++) Out << v[i];
				Out << YAML::EndSeq;
			}
			void operator()(const char* key, const glm::mat4& m) {
				Out << YAML::Key << key << YAML::Value << YAML::Flow << YAML::BeginSeq;
				for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) Out << m[c][r];
				Out << YAML::EndSeq;
			}
		};

		struct Reader {
			const YAML::Node& In;

			template<typename T>
			void operator()(const char* key, T& v) {
				const YAML::Node n = In[key];
				if (!n) return;
				try {
					if constexpr (std::is_enum_v<T>) v = static_cast<T>(n.as<int>());
					else if constexpr (std::is_same_v<T, uint8_t>) v = static_cast<uint8_t>(n.as<int>());
					else v = n.as<T>();
				}
				catch (const YAML::Exception&) {}
			}
			template<typename T, size_t N>
			void operator()(const char* key, T (&v)[N]) {
				const YAML::Node n = In[key];
				if (!n || !n.IsSequence()) return;
				for (size_t i = 0; i < N && i < n.size(); i++) { try { v[i] = n[i].as<T>(); } catch (const YAML::Exception&) {} }
			}
			void operator()(const char* key, glm::mat4& m) {
				const YAML::Node n = In[key];
				if (!n || !n.IsSequence() || n.size() != 16) return;
				for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) m[c][r] = n[c * 4 + r].as<float>();
			}
		};

		template<typename V, typename K>
		void KeyFields(V& v, K& k) {
			v("Co", k.Co); v("HandleLeft", k.HandleLeft); v("HandleRight", k.HandleRight);
			v("Interp", k.Interp); v("Ease", k.Ease); v("LeftType", k.LeftType); v("RightType", k.RightType);
			v("Back", k.Back); v("Amplitude", k.Amplitude); v("Period", k.Period);
		}

		template<typename V, typename M>
		void ModifierFields(V& v, M& m) {
			v("Type", m.Type); v("Muted", m.Muted);
			v("UseRange", m.UseRange); v("FrameStart", m.FrameStart); v("FrameEnd", m.FrameEnd);
			v("BlendIn", m.BlendIn); v("BlendOut", m.BlendOut);
			v("UseInfluence", m.UseInfluence); v("Influence", m.Influence);
			switch (m.Type) {
			case FModifierType::Generator:
				v("Additive", m.Additive); v("Factorised", m.Factorised); v("PolyOrder", m.PolyOrder); v("Coefficients", m.Coefficients);
				break;
			case FModifierType::Function:
				v("Function", m.Function); v("Additive", m.Additive);
				v("Amplitude", m.Amplitude); v("PhaseMultiplier", m.PhaseMultiplier); v("PhaseOffset", m.PhaseOffset); v("ValueOffset", m.ValueOffset);
				break;
			case FModifierType::Envelope:
				v("Reference", m.Reference); v("DefaultMin", m.DefaultMin); v("DefaultMax", m.DefaultMax);
				break;
			case FModifierType::Cycles:
				v("Before", m.Before); v("After", m.After); v("CyclesBefore", m.CyclesBefore); v("CyclesAfter", m.CyclesAfter);
				break;
			case FModifierType::Noise:
				v("Blend", m.Blend); v("Scale", m.Scale); v("Strength", m.Strength); v("Phase", m.Phase); v("Offset", m.Offset);
				v("Depth", m.Depth); v("Lacunarity", m.Lacunarity); v("Roughness", m.Roughness);
				break;
			case FModifierType::Limits:
				v("UseMinX", m.UseMinX); v("UseMaxX", m.UseMaxX); v("UseMinY", m.UseMinY); v("UseMaxY", m.UseMaxY);
				v("MinX", m.MinX); v("MaxX", m.MaxX); v("MinY", m.MinY); v("MaxY", m.MaxY);
				break;
			case FModifierType::Stepped:
				v("StepSize", m.StepSize); v("StepOffset", m.StepOffset);
				v("UseStepStart", m.UseStepStart); v("UseStepEnd", m.UseStepEnd); v("StepStart", m.StepStart); v("StepEnd", m.StepEnd);
				break;
			}
		}

		template<typename V, typename T>
		void TargetFields(V& v, T& t) {
			v("External", t.External); v("Entity", t.Entity); v("Bone", t.BoneName); v("HeadTail", t.HeadTail);
		}

		template<typename V, typename C>
		void ConstraintFields(V& v, C& c) {
			v("Name", c.Name); v("Enabled", c.Enabled); v("Influence", c.Influence);
			v("OwnerSpace", c.OwnerSpace); v("TargetSpace", c.TargetSpace); v("SpaceOnce", c.SpaceOnce);
			v("UseX", c.UseX); v("UseY", c.UseY); v("UseZ", c.UseZ);
			v("InvertX", c.InvertX); v("InvertY", c.InvertY); v("InvertZ", c.InvertZ); v("UseOffset", c.UseOffset);
			v("MixMode", c.MixMode); v("EulerOrder", c.EulerOrder); v("RemoveTargetShear", c.RemoveTargetShear);
			v("Power", c.Power); v("MakeUniform", c.MakeUniform); v("AddScale", c.AddScale);
			v("UseMin", c.UseMin); v("UseMax", c.UseMax); v("Min", c.Min); v("Max", c.Max); v("LegacyRotationLimit", c.LegacyRotationLimit);
			v("DistMode", c.DistMode); v("Distance", c.Distance); v("UseSoft", c.UseSoft); v("Soft", c.Soft);
			v("Track", c.Track); v("Up", c.Up); v("Lock", c.Lock); v("TargetZ", c.TargetZ);
			v("RestLength", c.RestLength); v("Bulge", c.Bulge); v("UseBulgeMin", c.UseBulgeMin); v("UseBulgeMax", c.UseBulgeMax);
			v("BulgeMin", c.BulgeMin); v("BulgeMax", c.BulgeMax); v("BulgeSmooth", c.BulgeSmooth); v("VolumeMode", c.VolumeMode); v("Keep", c.Keep);
			v("ChildLoc", c.ChildLoc); v("ChildRot", c.ChildRot); v("ChildScale", c.ChildScale);
			v("InverseMatrix", c.InverseMatrix); v("SetInversePending", c.SetInversePending);
			v("MapFrom", c.MapFrom); v("MapTo", c.MapTo); v("FromMin", c.FromMin); v("FromMax", c.FromMax); v("ToMin", c.ToMin); v("ToMax", c.ToMax);
			v("MapAxis", c.MapAxis); v("Extrapolate", c.Extrapolate); v("FromRotationMode", c.FromRotationMode);
			v("MixLocation", c.MixLocation); v("MixRotation", c.MixRotation); v("MixScale", c.MixScale);
			v("VolumeType", c.VolumeType); v("FreeAxis", c.FreeAxis); v("VolumeValue", c.VolumeValue);
			v("Offset", c.Offset); v("UseRotation", c.UseRotation);
			v("ChainLength", c.ChainLength); v("UseTail", c.UseTail); v("UseStretch", c.UseStretch); v("UseRotationTarget", c.UseRotationTarget);
			v("Weight", c.Weight); v("OrientWeight", c.OrientWeight); v("PoleAngle", c.PoleAngle); v("Iterations", c.Iterations); v("Tolerance", c.Tolerance);
		}

		template<typename V, typename L>
		void IKFields(V& v, L& l) {
			v("Lock", l.Lock); v("Limit", l.Limit); v("Min", l.Min); v("Max", l.Max); v("Stiffness", l.Stiffness); v("Stretch", l.Stretch);
		}

		template<typename V, typename T>
		void DriverTargetFields(V& v, T& t) {
			v("Object", t.Object); v("Bone", t.Bone); v("Path", t.Path);
			v("Channel", t.Channel); v("Space", t.Space); v("RotationMode", t.RotationMode);
		}
	}

	void Write(YAML::Emitter& out, const FCurve& c) {
		out << YAML::BeginMap;
		Writer w{ out };
		w("DataPath", c.DataPath); w("Index", c.ArrayIndex);
		if (!c.Group.empty()) w("Group", c.Group);
		w("Extrap", c.Extrap); w("Smoothing", c.Smoothing);
		w("Muted", c.Muted); w("ModifiersOff", c.ModifiersOff); w("Discrete", c.DiscreteValues); w("Integer", c.IntegerValues);
		out << YAML::Key << "Keys" << YAML::Value << YAML::BeginSeq;
		for (const Keyframe& k : c.Keys) { out << YAML::Flow << YAML::BeginMap; KeyFields(w, k); out << YAML::EndMap; }
		out << YAML::EndSeq;
		if (!c.Modifiers.empty()) {
			out << YAML::Key << "Modifiers" << YAML::Value << YAML::BeginSeq;
			for (const FModifier& m : c.Modifiers) {
				out << YAML::BeginMap;
				ModifierFields(w, m);
				if (m.Type == FModifierType::Envelope && !m.Envelope.empty()) {
					out << YAML::Key << "Points" << YAML::Value << YAML::BeginSeq;
					for (const EnvelopePoint& p : m.Envelope) out << YAML::Flow << YAML::BeginSeq << p.Frame << p.Min << p.Max << YAML::EndSeq;
					out << YAML::EndSeq;
				}
				out << YAML::EndMap;
			}
			out << YAML::EndSeq;
		}
		out << YAML::EndMap;
	}

	void Read(const YAML::Node& node, FCurve& c) {
		Reader r{ node };
		r("DataPath", c.DataPath); r("Index", c.ArrayIndex); r("Group", c.Group);
		r("Extrap", c.Extrap); r("Smoothing", c.Smoothing);
		r("Muted", c.Muted); r("ModifiersOff", c.ModifiersOff); r("Discrete", c.DiscreteValues); r("Integer", c.IntegerValues);
		c.Keys.clear();
		if (const YAML::Node keys = node["Keys"]; keys && keys.IsSequence())
			for (const YAML::Node& kn : keys) { Keyframe k; Reader kr{ kn }; KeyFields(kr, k); c.Keys.push_back(k); }
		c.Modifiers.clear();
		if (const YAML::Node mods = node["Modifiers"]; mods && mods.IsSequence()) {
			for (const YAML::Node& mn : mods) {
				FModifier m;
				Reader mr{ mn };
				mr("Type", m.Type);
				ModifierFields(mr, m);
				if (const YAML::Node pts = mn["Points"]; pts && pts.IsSequence())
					for (const YAML::Node& p : pts) if (p.IsSequence() && p.size() == 3) m.Envelope.push_back({ p[0].as<float>(), p[1].as<float>(), p[2].as<float>() });
				c.Modifiers.push_back(std::move(m));
			}
		}
		c.SortKeys();
	}

	void Write(YAML::Emitter& out, const Constraint& c) {
		out << YAML::BeginMap;
		Writer w{ out };
		w("Type", c.Type);
		ConstraintFields(w, c);
		out << YAML::Key << "Target" << YAML::Value << YAML::Flow << YAML::BeginMap; TargetFields(w, c.Target); out << YAML::EndMap;
		if (c.Type == ConstraintType::IK) { out << YAML::Key << "Pole" << YAML::Value << YAML::Flow << YAML::BeginMap; TargetFields(w, c.PoleTarget); out << YAML::EndMap; }
		out << YAML::EndMap;
	}

	void Read(const YAML::Node& node, Constraint& c) {
		Reader r{ node };
		r("Type", c.Type);
		ConstraintFields(r, c);
		if (const YAML::Node t = node["Target"]) { Reader tr{ t }; TargetFields(tr, c.Target); }
		if (const YAML::Node t = node["Pole"]) { Reader tr{ t }; TargetFields(tr, c.PoleTarget); }
	}

	void Write(YAML::Emitter& out, const IKLimits& l) {
		out << YAML::BeginMap;
		Writer w{ out };
		IKFields(w, l);
		out << YAML::EndMap;
	}

	void Read(const YAML::Node& node, IKLimits& l) {
		Reader r{ node };
		IKFields(r, l);
	}

	void Write(YAML::Emitter& out, const DrivenProperty& d) {
		out << YAML::BeginMap;
		Writer w{ out };
		w("DataPath", d.DataPath); w("Index", d.Index); w("Muted", d.Muted);
		w("Type", d.D.Type); w("Expression", d.D.Expression);
		out << YAML::Key << "Variables" << YAML::Value << YAML::BeginSeq;
		for (const DriverVariable& v : d.D.Variables) {
			out << YAML::BeginMap;
			w("Name", v.Name); w("Type", v.Type);
			const int count = (v.Type == DriverVarType::RotationalDifference || v.Type == DriverVarType::LocationDifference) ? 2 : 1;
			out << YAML::Key << "Targets" << YAML::Value << YAML::BeginSeq;
			for (int i = 0; i < count; i++) { out << YAML::Flow << YAML::BeginMap; DriverTargetFields(w, v.Targets[i]); out << YAML::EndMap; }
			out << YAML::EndSeq;
			out << YAML::EndMap;
		}
		out << YAML::EndSeq;
		if (!d.Curve.Keys.empty() || !d.Curve.Modifiers.empty()) { out << YAML::Key << "Curve" << YAML::Value; Write(out, d.Curve); }
		out << YAML::EndMap;
	}

	void Read(const YAML::Node& node, DrivenProperty& d) {
		Reader r{ node };
		r("DataPath", d.DataPath); r("Index", d.Index); r("Muted", d.Muted);
		r("Type", d.D.Type); r("Expression", d.D.Expression);
		d.D.Variables.clear();
		if (const YAML::Node vars = node["Variables"]; vars && vars.IsSequence()) {
			for (const YAML::Node& vn : vars) {
				DriverVariable v;
				Reader vr{ vn };
				vr("Name", v.Name); vr("Type", v.Type);
				if (const YAML::Node ts = vn["Targets"]; ts && ts.IsSequence())
					for (size_t i = 0; i < ts.size() && i < 2; i++) { Reader tr{ ts[i] }; DriverTargetFields(tr, v.Targets[i]); }
				d.D.Variables.push_back(std::move(v));
			}
		}
		d.Curve = {};
		if (const YAML::Node cn = node["Curve"]) Read(cn, d.Curve);
	}

	void Write(YAML::Emitter& out, const Action& a) {
		out << YAML::BeginMap;
		Writer w{ out };
		w("Name", a.Name); w("ManualRange", a.ManualFrameRange); w("Range", a.FrameRange); w("Cyclic", a.Cyclic);
		out << YAML::Key << "Curves" << YAML::Value << YAML::BeginSeq;
		for (const FCurve& c : a.Curves) Write(out, c);
		out << YAML::EndSeq;
		out << YAML::EndMap;
	}

	void Read(const YAML::Node& node, Action& a) {
		Reader r{ node };
		r("Name", a.Name); r("ManualRange", a.ManualFrameRange); r("Range", a.FrameRange); r("Cyclic", a.Cyclic);
		a.Curves.clear();
		if (const YAML::Node cs = node["Curves"]; cs && cs.IsSequence())
			for (const YAML::Node& cn : cs) { FCurve c; Read(cn, c); a.Curves.push_back(std::move(c)); }
		a.InvalidateBindings();
	}
}
