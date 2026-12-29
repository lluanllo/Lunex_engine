#include "stpch.h"
#include "ScenePasses.h"

#include "Renderer/PostProcess/ColorGrade.h"
#include "Renderer/PostProcess/PostProcessRenderer.h"

#include <algorithm>
#include <cstring>

namespace Lunex::VulkanScene::Passes {

	namespace {
		bool IsSelected(const VulkanRenderView& view, int entity) {
			return std::find(view.Selected.begin(), view.Selected.end(), entity) != view.Selected.end();
		}

		template<typename Fn>
		void ForEachVisible(const SceneFrameData& data, Fn&& fn) {
			for (const std::vector<DrawItem>* list : { &data.Draws, &data.Transparent })
				for (const DrawItem& d : *list) if (d.Crowd < 0) fn(d);   // (where a crowd is only the GPU knows)
		}

		void ToneMap(PassContext& pc, const BloomResult& bloom, VkPipeline pipeline) {
			const PostProcessConfig& pp = PostProcessRenderer::ForView();
			const ViewTargets& vt = pc.Targets;
			const bool post = pc.View.PostProcess;
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			BindPostSet(pc, PostSet(pc, vt.HDR.get(), bloom.Chain ? vt.Bloom[0].get() : nullptr, bloom.Flare ? vt.Flare.get() : nullptr));
			const ColorGrade grade = post ? ColorGrade::Of(pp) : ColorGrade();
			const PostGradePush push{ {
				glm::vec4(pp.BloomIntensity, post ? pp.Exposure * vt.EyeExposure : 1.0f, post ? pp.Gamma : 2.2f, pp.ChromaticAberrationIntensity),
				glm::vec4(pp.VignetteIntensity, pp.VignetteRoundness, pp.VignetteSmoothness, pp.LensFlareIntensity), {},
				glm::ivec4((bloom.Visible ? 1 : 0) | (bloom.Flare ? 2 : 0), post && pp.EnableVignette ? 1 : 0, post && pp.EnableChromaticAberration ? 1 : 0, post ? pp.ToneMapOperator : 0) },
				grade.White, grade.Shadows, glm::vec4(glm::vec3(grade.Mids), post ? grade.Mids.w : 0.0f), grade.Highlights };
			vkCmdPushConstants(pc.Cmd, pc.Pipelines().PostLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
			DrawFullscreen(pc.Cmd);
		}

		// Wires of every mesh (selected ones highlighted); "only wires" hides the image
		void Clusters(PassContext& pc, const SceneFrameData& data, const DrawLists& lists, VkPipeline pipeline, bool groups) {
			const ClusterCulling& clusters = pc.Resources.Clusters;
			if (!pipeline || !clusters.HasCameraWork()) return;
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			const auto draw = [&](int entity) {
				for (const DrawBatch& batch : lists.Opaque) {
					if (batch.Job < 0) continue;
					for (const bool again : { false, true }) {
						PushData push{ glm::mat4(0.0f), entity >= 0 ? 1 : 0, entity };
						if (groups) { const VkDeviceAddress at = clusters.CommandsOf(batch.Job, again); std::memcpy(&push.Model, &at, sizeof(at)); }
						PushDraw(pc, push);
						clusters.Draw(pc.Cmd, *data.Draws[batch.Item].Mesh, batch.Job, again);
					}
				}
			};
			draw(-1);
			// (bricks: a color for each voxel)
			if (groups && pc.Pipelines().VoxelGroupPipe) {
				vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().VoxelGroupPipe);
				for (const DrawBatch& batch : lists.Opaque) {
					if (batch.VoxelJob < 0) continue;
					const GPUMesh& mesh = *data.Draws[batch.Item].Mesh;
					ClusterCulling::PushVoxels(pc, mesh, PushData{});
					for (const bool again : { false, true }) clusters.Draw(pc.Cmd, mesh, batch.VoxelJob, again);
				}
			}
			// The selected ones again, highlighted
			if (!groups) for (size_t i = 0; i < pc.View.Selected.size() && i < 16; i++) draw(pc.View.Selected[i]);
		}

		void Wireframe(PassContext& pc, const SceneFrameData& data, const DrawLists& lists) {
			const VulkanRenderView& view = pc.View;
			const ScenePipelines& pipes = pc.Pipelines();
			if (view.Wireframe == 3) {
				ForEachVisible(data, [&](const DrawItem& d) {
					if (d.Clusters || !pipes.LevelPipes[d.Skinned ? 1 : 0]) return;
					vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.LevelPipes[d.Skinned ? 1 : 0]);
					PushDraw(pc, { d.Model, d.Lod + 1, d.Entity, d.BoneOffset, d.Skinned ? 1 : 0, -1, d.PrevBones });
					DrawGeometry(pc.Cmd, d, 1, 0, d.Lod);
				});
				Clusters(pc, data, lists, pipes.ClusterGroupPipe, true);
				return;
			}
			if (view.Wireframe == 0 || !pipes.WirePipes[0][0]) return;
			const int xray = view.Wireframe == 2 ? 1 : 0;
			if (xray) {
				VkClearAttachment clear{ VK_IMAGE_ASPECT_COLOR_BIT, 0, {} };
				clear.clearValue.color = { { 0.17f, 0.17f, 0.18f, 1.0f } };
				const VkClearRect rect{ { { 0, 0 }, { pc.Width(), pc.Height() } }, 0, 1 };
				vkCmdClearAttachments(pc.Cmd, 1, &clear, 1, &rect);
			}
			VkPipeline bound = VK_NULL_HANDLE;
			ForEachVisible(data, [&](const DrawItem& d) {
				const VkPipeline pipeline = pipes.WirePipes[d.Skinned ? 1 : 0][xray];
				if (!pipeline || (d.Clusters && !xray)) return;
				if (pipeline != bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline); bound = pipeline; }
				PushDraw(pc, { d.Model, (IsSelected(view, d.Entity) ? 1 : 0) | (xray ? 2 : 0), d.Entity, d.BoneOffset, d.Skinned ? 1 : 0, -1, d.PrevBones });
				DrawGeometry(pc.Cmd, d, 1, 0, d.Lod);   // (over the depth of the triangles that were drawn)
			});
			if (!xray) Clusters(pc, data, lists, pipes.ClusterWirePipe, false);
		}

		// Weight paint of a mesh without skeleton: the values of the group, in this frame's buffer, as a second stream
		// of the vertices. The whole mesh is drawn (its levels of detail and clusters index the same vertices)
		void WeightPaintStatic(PassContext& pc, const SceneFrameData& data) {
			const VulkanRenderView& view = pc.View;
			const ScenePipelines& pipes = pc.Pipelines();
			if (!pipes.WeightStaticPipe) return;
			std::vector<VkDeviceSize> offsets;
			VkDeviceSize size = 0;
			for (const auto& [mesh, values] : *view.WeightValues) { offsets.push_back(size); size += values.size() * sizeof(float); }
			if (size == 0) return;
			DynamicBuffer& buffer = pc.Frame.PaintWeights;
			buffer.Ensure(size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
			for (size_t i = 0; i < view.WeightValues->size(); i++) {
				const std::vector<float>& values = (*view.WeightValues)[i].second;
				std::memcpy(static_cast<char*>(buffer.Buf.Memory.Mapped) + offsets[i], values.data(), values.size() * sizeof(float));
			}
			bool bound = false;
			ForEachVisible(data, [&](const DrawItem& d) {
				if (d.Entity != view.WeightEntity || d.Skinned) return;
				for (size_t i = 0; i < view.WeightValues->size(); i++) {
					const auto& [mesh, values] = (*view.WeightValues)[i];
					if (mesh != d.Mesh->MeshID || values.size() != d.Mesh->VertexCount) continue;
					if (!bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.WeightStaticPipe); bound = true; }
					vkCmdBindVertexBuffers(pc.Cmd, 1, 1, &buffer.Buf.Handle, &offsets[i]);
					PushDraw(pc, { d.Model, view.WeightZeroBlack ? 0x10000 : 0, d.Entity });
					DrawGeometry(pc.Cmd, d, 1, 0, kLodFull);
					break;
				}
			});
		}

		// Weight paint: the painted mesh with the weights of the active bone (Blender's ramp)
		void WeightPaint(PassContext& pc, const SceneFrameData& data) {
			const VulkanRenderView& view = pc.View;
			const ScenePipelines& pipes = pc.Pipelines();
			if (view.WeightEntity < 0) return;
			if (view.WeightValues) { WeightPaintStatic(pc, data); return; }
			if (!pipes.WeightPipe) return;
			bool bound = false;
			ForEachVisible(data, [&](const DrawItem& d) {
				if (d.Entity != view.WeightEntity || !d.Skinned) return;
				if (!bound) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.WeightPipe); bound = true; }
				const int bone = (view.WeightBone & 0xFFFF) | (view.WeightZeroBlack ? 0x10000 : 0);
				PushDraw(pc, { d.Model, view.WeightBone < 0 ? 0xFFFF : bone, d.Entity, d.BoneOffset, 1 });
				DrawGeometry(pc.Cmd, d, 1, 0, d.Lod);   // (over the depth of the triangles that were drawn)
			});
		}

		void Outline(PassContext& pc) {
			const ScenePipelines& pipes = pc.Pipelines();
			VulkanTexture2D* maskTex[1] = { pc.Targets.Mask.get() };
			const VkDescriptorSet maskSet = pc.Resources.MaterialSets.Get(maskTex, 1, false);
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.OutlinePipe);
			BindFrameSet(pc, pipes.Layout);
			vkCmdBindDescriptorSets(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.Layout, 1, 1, &maskSet, 0, nullptr);
			DrawFullscreen(pc.Cmd);
		}
	}

	bool SelectionMask(PassContext& pc, const SceneFrameData& data) {
		const VulkanRenderView& view = pc.View;
		bool any = false;
		if (!view.Selected.empty()) ForEachVisible(data, [&](const DrawItem& d) { any = any || IsSelected(view, d.Entity); });
		if (!any) return false;
		const ScenePipelines& pipes = pc.Pipelines();
		ViewTargets& vt = pc.Targets;
		BeginColorPass(pc.Cmd, vt.Mask.get(), true);
		VkPipeline bound = VK_NULL_HANDLE;
		ForEachVisible(data, [&](const DrawItem& d) {
			if (!IsSelected(view, d.Entity)) return;
			const VkPipeline pipeline = d.Skinned ? pipes.MaskSkinnedPipe : pipes.MaskPipe;
			if (pipeline != bound) {
				vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
				BindFrameSet(pc, pipes.Layout);
				bound = pipeline;
			}
			PushDraw(pc, { d.Model, 0, d.Entity, d.BoneOffset, d.Skinned ? 1 : 0, -1, d.PrevBones });
			DrawGeometry(pc.Cmd, d, 1, 0, d.Lod);   // (over the depth of the triangles that were drawn)
		});
		vkCmdEndRendering(pc.Cmd);
		vt.Mask->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
		return true;
	}

	void Composite(PassContext& pc, const BloomResult& bloom, const SceneFrameData& data, const DrawLists& lists, bool outline, const Packed2D& batches) {
		ViewTargets& vt = pc.Targets;
		const ScenePipelines& pipes = pc.Pipelines();
		// FXAA: tone mapped into its own image first, smoothed into the output under the overlays
		const bool fxaa = pc.View.PostProcess && PostProcessRenderer::ForView().AntiAliasing == 1 && pipes.FxaaPipe && pipes.ToneMapPipe;
		const bool styled = pc.View.PostProcess && data.Style.Has(false) && pipes.ToneMapPipe;
		if (fxaa || styled) {
			if (!vt.ToneMapped) vt.ToneMapped = CreateRef<VulkanTexture2D>(RHI::TextureDesc::RenderTarget(pc.Width(), pc.Height(), RHI::TextureFormat::RGBA8));
			BeginColorPass(pc.Cmd, vt.ToneMapped.get(), false);
			ToneMap(pc, bloom, pipes.ToneMapPipe);
			vkCmdEndRendering(pc.Cmd);
			vt.ToneMapped->Transition(pc.Cmd, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
			if (styled) StyleAfterToneMapping(pc, data.Style, !fxaa);
		}
		vt.Output->Transition(pc.Cmd, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		vt.Depth->Transition(pc.Cmd, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);   // (a pass that gave up may have left it for reading)
		VkRenderingAttachmentInfo colors[2] = {
			Attachment(vt.Output.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
			Attachment(vt.Entity.get(), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, false),
		};
		if (fxaa || !styled) colors[0].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;   // fully covered by the tone mapping
		const VkRenderingAttachmentInfo depth = Attachment(vt.Depth.get(), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, false);
		BeginPass(pc.Cmd, pc.Width(), pc.Height(), colors, 2, &depth);
		if (fxaa) {
			vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipes.FxaaPipe);
			BindPostSet(pc, PostSet(pc, vt.ToneMapped.get(), nullptr));
			PushPost(pc, { glm::vec4(1.0f / pc.Width(), 1.0f / pc.Height(), 0.0f, 0.0f), {}, {}, {} });
			DrawFullscreen(pc.Cmd);
		}
		else if (!styled) ToneMap(pc, bloom, pipes.CompositePipe);
		BindFrameSet(pc, pc.Pipelines().Layout);
		Wireframe(pc, data, lists);
		WeightPaint(pc, data);
		if (pc.View.DrawGrid) { vkCmdBindPipeline(pc.Cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pc.Pipelines().GridPipe); DrawFullscreen(pc.Cmd); }
		if (batches.HasOverlay) Draw2D(pc.Cmd, pc.Resources, pc.Frame, batches, true, nullptr, pc.Stats);
		if (outline) Outline(pc);
		vkCmdEndRendering(pc.Cmd);
	}

}
